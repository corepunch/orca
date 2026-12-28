#include <source/core/animation.h>
#include <source/core/property/property_internal.h>
#include <math.h>

// The property slot holds the visible sample. Only the requested destination
// writes through a two-way binding. Repeated binding evaluations must not
// restart an interpolation that is already heading to the same value.
struct target_interpolation {
  struct Property *property;
  struct PropertyTargetEasingInterpolator *curve;
  size_t offset, length;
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

static bool_t
ResolveInterpolationField(struct target_interpolation *track, char const *path)
{
  struct Property *property = track->property;
  track->length = PROP_GetSize(property);
  if (!path || !*path || !strcmp(path, "Whole")) return TRUE;
  char const *type = PROP_GetType(property) == kDataTypeColor ? "Color" : PROP_GetUserData(property);
  while (type && *path) {
    struct StructDesc const *desc = OBJ_FindStructDesc(type);
    if (!desc) return FALSE;
    size_t length = strcspn(path, ".");
    struct PropertyType const *field = NULL;
    FOR_LOOP(i, desc->NumProperties) {
      char const *name = desc->Properties[i].Name;
      if (strlen(name) == length && !strncmp(name, path, length)) {
        field = &desc->Properties[i];
        break;
      }
    }
    if (!field || !field->DataSize || field->Offset + field->DataSize > track->length) return FALSE;
    track->offset += field->Offset;
    track->length = field->DataSize;
    path += length;
    if (!*path) return TRUE;
    path++;
    type = field->TypeString;
  }
  return FALSE;
}

static void
BindInterpolator(struct Object *object, struct target_interpolation **slot, char const *name,
                 char const *field)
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
  if (!ResolveInterpolationField(track, field)) {
    Con_Error("Cannot interpolate field '%s' of '%s'", field, name);
    free(track);
    return;
  }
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
  if (track->curve && !track->curve->Enabled) return FALSE;
  if (track->running && !memcmp(target, source, size)) return TRUE;
  unsigned char const *visible = PROP_GetValue(property);
  if (!visible) return FALSE;
  size_t begin = track->offset, end = begin + track->length;
  unsigned char const *requested = source;
  bool_t sameField = track->running && !memcmp(target + begin, requested + begin, track->length);
  if (!sameField) {
    bool_t fromTarget = track->running && track->curve && track->curve->InterpolationIfInterruptedMode ==
      kInterpolationIfInterruptedModeStartFromCurrentTargetValue;
    unsigned char const *current = fromTarget ? target : visible;
    track->running = FALSE;
    if (!memcmp(current + begin, requested + begin, track->length)) return FALSE;
    memcpy(track->values + begin, current + begin, track->length);
    track->start = ANIM_GetTime();
    track->running = TRUE;
    OBJ_RequestAnimate(property->object);
  }
  // An unrelated field write must neither animate nor restart the selected field.
  memcpy(track->values, source, begin);
  memcpy(track->values + end, requested + end, size - end);
  memcpy(target, source, size);
  bool_t changed = memcmp(visible, requested, begin) ||
                   memcmp(visible + end, requested + end, size - end);
  if (changed) {
    unsigned char *slot = property->value;
    memcpy(slot, target, begin);
    memcpy(slot + end, target + end, size - end);
    PROP_SetDirty(property);
  }
  if (property->binding) {
    struct Property write = *property;
    write.value = target;
    write.flags |= PF_MODIFIED;
    PROP_WriteBindingSource(&write);
  }
  if (changed) PROP_NotifyChanged(property);
  return TRUE;
}

// Exact step response of x'' + drag*x' + acceleration*x = 0 from rest.
// Use the critical limit for coincident roots and snap the final 0.01%.
static float
SpringProgress(struct PropertyTargetInterpolator *spring, float seconds)
{
  double k = spring->Acceleration;
  if (k <= 0) return 1;
  // Combine the critical response with the supplied drag. This keeps
  // even a small drag effective without allowing an underdamped spring.
  double critical = sqrt(k), half = hypot(critical, MAX(0, spring->Drag) * 0.5);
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

static char const *
InterpolatorSource(struct Object *object, char const *name)
{
  return name && *name ? name : OBJ_GetName(object);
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
      _SendMessage(object, PropertyTargetEasingInterpolator, Completed, .Property = PROP_GetName(property),
                   .SourceName = InterpolatorSource(object, curve->InterpolatorName));
    if (spring && spring->NotifyInterpolationCompleted)
      _SendMessage(object, PropertyTargetInterpolator, Completed, .Property = PROP_GetName(property),
                   .SourceName = InterpolatorSource(object, spring->InterpolatorName));
  }
  return TRUE;
}

static void
BindSpringInterpolator(struct Object *object, struct PropertyTargetInterpolator *spring)
{
  char const *name = spring->InterpolatedPropertyType;
  BindInterpolator(object, &spring->_runtime, name && *name ? name : spring->InterpolatedProperty,
                   spring->InterpolatedPropertyField);
}

HANDLER(PropertyTargetInterpolator, Object, Start)
{
  BindSpringInterpolator(hObject, pPropertyTargetInterpolator);
  return FALSE;
}

HANDLER(PropertyTargetInterpolator, Object, PropertyChanged)
{
  if (!pPropertyChanged || !pPropertyChanged->Property || !(OBJ_GetFlags(hObject) & OF_STARTED)) return FALSE;
  uint32_t id = PROP_GetLongIdentifier(pPropertyChanged->Property);
  if (id == ID_PropertyTargetInterpolator_InterpolatedProperty ||
      id == ID_PropertyTargetInterpolator_InterpolatedPropertyType ||
      id == ID_PropertyTargetInterpolator_InterpolatedPropertyField)
    BindSpringInterpolator(hObject, pPropertyTargetInterpolator);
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
  BindInterpolator(hObject, &pPropertyTargetInterpolator->_runtime, NULL, NULL);
  return FALSE;
}

static void
BindEasingInterpolator(struct Object *object, struct PropertyTargetEasingInterpolator *curve)
{
  char const *name = curve->InterpolatedPropertyType;
  BindInterpolator(object, &curve->_runtime, name && *name ? name : curve->InterpolatedProperty,
                   curve->InterpolatedPropertyField);
  if (curve->_runtime) curve->_runtime->curve = curve;
}

HANDLER(PropertyTargetEasingInterpolator, Object, Start)
{
  BindEasingInterpolator(hObject, pPropertyTargetEasingInterpolator);
  return FALSE;
}

HANDLER(PropertyTargetEasingInterpolator, PropertyTargetEasingInterpolator, SetEnabled)
{
  if (!pSetEnabled) return FALSE;
  char const *name = InterpolatorSource(hObject, pPropertyTargetEasingInterpolator->InterpolatorName);
  if (pSetEnabled->TargetName && *pSetEnabled->TargetName && (!name || strcmp(name, pSetEnabled->TargetName)))
    return FALSE;
  PROP_SetValue(OBJ_FindLongProperty(hObject, ID_PropertyTargetEasingInterpolator_Enabled), &pSetEnabled->Enabled);
  return FALSE;
}

HANDLER(PropertyTargetEasingInterpolator, Object, PropertyChanged)
{
  if (!pPropertyChanged || !pPropertyChanged->Property || !(OBJ_GetFlags(hObject) & OF_STARTED)) return FALSE;
  struct PropertyTargetEasingInterpolator *curve = pPropertyTargetEasingInterpolator;
  uint32_t id = PROP_GetLongIdentifier(pPropertyChanged->Property);
  if (id == ID_PropertyTargetEasingInterpolator_InterpolatedProperty ||
      id == ID_PropertyTargetEasingInterpolator_InterpolatedPropertyType ||
      id == ID_PropertyTargetEasingInterpolator_InterpolatedPropertyField)
    BindEasingInterpolator(hObject, curve);
  if (id == ID_PropertyTargetEasingInterpolator_Enabled && !curve->Enabled &&
      curve->_runtime && curve->_runtime->running) {
    // Disabling exposes the requested value immediately without a completion.
    struct target_interpolation *track = curve->_runtime;
    track->running = FALSE;
    PROP_SetValue(track->property, track->values + PROP_GetSize(track->property));
  }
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
  BindInterpolator(hObject, &pPropertyTargetEasingInterpolator->_runtime, NULL, NULL);
  return FALSE;
}
