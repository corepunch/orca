#include <source/core/animation.h>
#include <source/core/property/property_internal.h>
#include <math.h>

// The property slot holds the visible sample. Only the requested destination
// writes through a two-way binding. Repeated binding evaluations must not
// restart an interpolation that is already heading to the same value.
struct target_interpolation {
  struct Property *property;
  uint32_t start;
  bool_t running;
  unsigned char values[]; // origin, destination, sample
};

static bool_t
CanInterpolate(struct Property *property)
{
  if (!property || property->pdesc->IsArray || property->pdesc->IsPointer ||
      property->pdesc->IsReadOnly || !PROP_GetSize(property)) return FALSE;
  switch (PROP_GetType(property)) {
    case kDataTypeInt: return PROP_GetSize(property) == sizeof(int32_t);
    case kDataTypeFloat: return PROP_GetSize(property) == sizeof(float) ||
                                PROP_GetSize(property) == sizeof(double);
    case kDataTypeColor: return PROP_GetSize(property) == sizeof(struct color);
    case kDataTypeStruct: {
      char const *type = PROP_GetUserData(property);
      return type && !(PROP_GetSize(property) % sizeof(float)) &&
                     (!strcmp(type, "Vector2D") || !strcmp(type, "Vector3D") ||
                      !strcmp(type, "Vector4D") || !strcmp(type, "Transform2D") ||
                      !strcmp(type, "Transform3D"));
    }
    default: return FALSE;
  }
}

static void
BindInterpolator(struct Object *object, struct target_interpolation **slot, char const *name)
{
  if (*slot) {
    (*slot)->property->interpolation = NULL;
    free(*slot);
    *slot = NULL;
  }
  if (!name || !*name) return;
  struct Property *property = OBJ_FindPropertyByPath(object, name);
  if (!CanInterpolate(property) || property->object != object || property->interpolation) {
    Con_Error("Cannot interpolate '%s'. Choose a local numeric property with no other interpolator.", name);
    return;
  }
  struct target_interpolation *track = calloc(1, sizeof(*track) + 3 * PROP_GetSize(property));
  if (!track) return;
  track->property = property;
  *slot = property->interpolation = track;
}

void
PROP_StopInterpolation(struct Property *property, void *destination)
{
  struct target_interpolation *track = property->interpolation;
  if (!track->running) return;
  track->running = FALSE;
  size_t size = PROP_GetSize(property);
  if (destination) memcpy(destination, track->values + size, size);
}

bool_t
PROP_ChangeTarget(struct Property *property, void const *source)
{
  struct target_interpolation *track = property->interpolation;
  size_t size = PROP_GetSize(property);
  unsigned char *target = track->values + size;
  if (track->running && !memcmp(target, source, size)) return TRUE;
  void const *current = PROP_GetValue(property);
  track->running = FALSE;
  if (!current || !memcmp(current, source, size)) return FALSE;
  memcpy(track->values, current, size);
  memcpy(target, source, size);
  track->start = ANIM_GetTime();
  track->running = TRUE;
  OBJ_RequestAnimate(property->object);
  if (property->binding) {
    struct Property requested = *property;
    requested.value = target;
    requested.flags |= PF_MODIFIED;
    PROP_WriteBindingSource(&requested);
  }
  return TRUE;
}

// Exact step response of x'' + drag*x' + acceleration*x = 0 from rest.
// Use the critical limit for coincident roots and snap the final 0.01%.
static float
SpringProgress(struct PropertyTargetInterpolator *spring, float seconds)
{
  double k = spring->Acceleration;
  if (k <= 0) return 1;
  double critical = sqrt(k), half = spring->Drag * 0.5;
  double remaining;
  if (half <= critical) {
    remaining = (1 + critical * seconds) * exp(-critical * seconds);
  } else {
    double fast = half + sqrt(half * half - k), slow = k / fast;
    remaining = (fast * exp(-slow * seconds) - slow * exp(-fast * seconds)) / (fast - slow);
  }
  return remaining <= 0.0001 ? 1 : (float)(1 - remaining);
}

static void
SampleValue(struct target_interpolation *track, unsigned char *sample, size_t size, float progress)
{
  unsigned char const *from = track->values, *to = from + size;
  if (PROP_GetType(track->property) == kDataTypeInt && track->property->pdesc->IsUnsigned) {
    uint32_t a, b;
    memcpy(&a, from, sizeof(a));
    memcpy(&b, to, sizeof(b));
    double value = a + ((double)b - a) * progress;
    uint32_t result = (uint32_t)round(fmax(0, fmin(UINT32_MAX, value)));
    memcpy(sample, &result, sizeof(result));
  } else if (PROP_GetType(track->property) == kDataTypeInt) {
    int32_t a, b;
    memcpy(&a, from, sizeof(a));
    memcpy(&b, to, sizeof(b));
    double value = a + ((double)b - a) * progress;
    int32_t result = (int32_t)round(fmax(INT32_MIN, fmin(INT32_MAX, value)));
    memcpy(sample, &result, sizeof(result));
  } else if (PROP_GetType(track->property) == kDataTypeFloat && size == sizeof(double)) {
    double a, b;
    memcpy(&a, from, sizeof(a));
    memcpy(&b, to, sizeof(b));
    double value = a + (b - a) * progress;
    memcpy(sample, &value, sizeof(value));
  } else {
    for (size_t i = 0; i < size; i += sizeof(float)) {
      float a, b;
      memcpy(&a, from + i, sizeof(a));
      memcpy(&b, to + i, sizeof(b));
      float value = a + (b - a) * progress;
      memcpy(sample + i, &value, sizeof(value));
    }
  }
}

static bool_t
AdvanceInterpolator(struct target_interpolation *track, struct PropertyTargetInterpolator *spring,
                    struct PropertyTargetEasingInterpolator *curve)
{
  if (!track || !track->running) return FALSE;
  struct Property *property = track->property;
  struct Object *object = property->object;
  uint32_t elapsed = ANIM_GetTime() - track->start;
  float progress;
  bool_t done;
  if (curve) {
    done = curve->InterpolationDuration <= 0 || elapsed >= (uint32_t)curve->InterpolationDuration;
    progress = done ? 1 : anim_interpolate(curve->EasingFunction, curve->EasingMode,
                                          (float)elapsed / curve->InterpolationDuration);
  } else {
    progress = SpringProgress(spring, elapsed * 0.001f);
    done = progress >= 1;
  }
  size_t size = PROP_GetSize(property);
  unsigned char *target = track->values + size, *sample = target + size;
  if (done) memcpy(sample, target, size);
  else SampleValue(track, sample, size, progress);
  track->running = !done;
  if (!done) OBJ_RequestAnimate(object);
  if (memcmp(property->value, sample, size)) {
    memcpy(property->value, sample, size);
    PROP_SetDirty(property);
    PROP_NotifyChanged(property);
  }
  if (done) {
    if (curve && curve->NotifyInterpolationCompleted)
      _SendMessage(object, PropertyTargetEasingInterpolator, Completed, .Property = PROP_GetName(property));
    if (spring && spring->NotifyInterpolationCompleted)
      _SendMessage(object, PropertyTargetInterpolator, Completed, .Property = PROP_GetName(property));
  }
  return TRUE;
}

HANDLER(PropertyTargetInterpolator, Object, Start)
{
  BindInterpolator(hObject, &pPropertyTargetInterpolator->_runtime, pPropertyTargetInterpolator->InterpolatedProperty);
  return FALSE;
}

HANDLER(PropertyTargetInterpolator, Object, PropertyChanged)
{
  if (pPropertyChanged && pPropertyChanged->Property && (OBJ_GetFlags(hObject) & OF_STARTED) &&
      PROP_GetLongIdentifier(pPropertyChanged->Property) == ID_PropertyTargetInterpolator_InterpolatedProperty)
    BindInterpolator(hObject, &pPropertyTargetInterpolator->_runtime, pPropertyTargetInterpolator->InterpolatedProperty);
  return FALSE;
}

HANDLER(PropertyTargetInterpolator, Object, Animate)
{
  return AdvanceInterpolator(pPropertyTargetInterpolator->_runtime, pPropertyTargetInterpolator, NULL);
}

HANDLER(PropertyTargetInterpolator, Object, Detached)
{
  if (pPropertyTargetInterpolator->_runtime) pPropertyTargetInterpolator->_runtime->running = FALSE;
  return FALSE;
}

HANDLER(PropertyTargetInterpolator, Object, Release)
{
  BindInterpolator(hObject, &pPropertyTargetInterpolator->_runtime, NULL);
  return FALSE;
}

HANDLER(PropertyTargetEasingInterpolator, Object, Start)
{
  BindInterpolator(hObject, &pPropertyTargetEasingInterpolator->_runtime, pPropertyTargetEasingInterpolator->InterpolatedProperty);
  return FALSE;
}

HANDLER(PropertyTargetEasingInterpolator, Object, PropertyChanged)
{
  if (pPropertyChanged && pPropertyChanged->Property && (OBJ_GetFlags(hObject) & OF_STARTED) &&
      PROP_GetLongIdentifier(pPropertyChanged->Property) == ID_PropertyTargetEasingInterpolator_InterpolatedProperty)
    BindInterpolator(hObject, &pPropertyTargetEasingInterpolator->_runtime, pPropertyTargetEasingInterpolator->InterpolatedProperty);
  return FALSE;
}

HANDLER(PropertyTargetEasingInterpolator, Object, Animate)
{
  return AdvanceInterpolator(pPropertyTargetEasingInterpolator->_runtime, NULL, pPropertyTargetEasingInterpolator);
}

HANDLER(PropertyTargetEasingInterpolator, Object, Detached)
{
  if (pPropertyTargetEasingInterpolator->_runtime) pPropertyTargetEasingInterpolator->_runtime->running = FALSE;
  return FALSE;
}

HANDLER(PropertyTargetEasingInterpolator, Object, Release)
{
  BindInterpolator(hObject, &pPropertyTargetEasingInterpolator->_runtime, NULL);
  return FALSE;
}
