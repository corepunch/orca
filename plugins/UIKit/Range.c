#include "Layout.h"
#include <include/orca.h>
#include <UIKit/UIKit.h>
#include <include/renderer.h>
#include <math.h>

static float
Range_Normalize(struct Range *range, float value)
{
  float minimum = range->MinimumValue;
  float maximum = MAX(range->MinimumValue, range->MaximumValue);
  if (!isfinite(value)) value = minimum;
  value = MAX(minimum, MIN(maximum, value));
  if (value != maximum && range->StepValue > 0 && isfinite(range->StepValue))
    value = minimum + roundf((value - minimum) / range->StepValue) * range->StepValue;
  return MAX(minimum, MIN(maximum, value));
}

static float
Range_NormalizedValue(struct Range *range)
{
  float extent = range->MaximumValue - range->MinimumValue;
  if (!(extent > 0) || !isfinite(extent)) return 0;
  return MAX(0, MIN(1, (range->Value - range->MinimumValue) / extent));
}

static void
Range_PostValueChanged(struct Object *object, float oldValue, float value)
{
  struct Range_ValueChangedEventArgs args = { .OldValue = oldValue, .Value = value };
  axPostMessageDataW(object, ID_Range_ValueChanged, 0, &args, sizeof(args));
}

static void
Range_SetNormalizedProperty(struct Object *object, struct Range *range)
{
  struct Property *property = OBJ_FindLongProperty(object, ID_Range_NormalizedValue);
  if (!property) return;
  float normalized = Range_NormalizedValue(range);
  if (fabsf(normalized - range->NormalizedValue) > 0.000001f) {
    range->_normalizing = TRUE;
    PROP_SetValue(property, &normalized);
    range->_normalizing = FALSE;
  }
}

HANDLER(Range, Object, Create)
{
  pRange->_normalizing = TRUE;
  float value = Range_Normalize(pRange, pRange->Value);
  struct Property *valueProperty = OBJ_FindLongProperty(hObject, ID_Range_Value);
  if (valueProperty && value != pRange->Value) PROP_SetValue(valueProperty, &value);
  pRange->_normalizing = FALSE;
  pRange->_lastValue = value;
  Range_SetNormalizedProperty(hObject, pRange);
  return FALSE;
}

HANDLER(Range, Object, PropertyChanged)
{
  if (!pPropertyChanged->Property || pRange->_normalizing) return FALSE;
  uint32_t id = PROP_GetLongIdentifier(pPropertyChanged->Property);
  if (id == ID_Range_Orientation || id == ID_Range_TrackColor ||
      id == ID_Range_FillColor || id == ID_Range_ThumbColor || id == ID_Range_ThumbSize) {
    OBJ_SetDirty(hObject);
    return FALSE;
  }
  if (id != ID_Range_Value && id != ID_Range_MinimumValue &&
      id != ID_Range_MaximumValue && id != ID_Range_StepValue)
    return FALSE;

  float oldValue = pRange->_lastValue;
  // Initial values and bounds may arrive in any order from an XML or Lua object.
  if (id == ID_Range_Value) pRange->_initialValue = pRange->Value;
  float requested = (OBJ_GetFlags(hObject) & OF_STARTED) ? pRange->Value : pRange->_initialValue;
  pRange->_normalizing = TRUE;
  float value = Range_Normalize(pRange, requested);
  if (value != pRange->Value) {
    struct Property *valueProperty = OBJ_FindLongProperty(hObject, ID_Range_Value);
    if (valueProperty) PROP_SetValue(valueProperty, &value);
  }
  pRange->_normalizing = FALSE;
  value = Range_Normalize(pRange, pRange->Value);
  pRange->_lastValue = value;
  Range_SetNormalizedProperty(hObject, pRange);
  if (fabsf(value - oldValue) > 0.000001f) {
    Range_PostValueChanged(hObject, oldValue, value);
    OBJ_SetDirty(hObject);
  }
  return FALSE;
}

static void
Range_SetValue(struct Object *object, struct Range *range, float value)
{
  value = Range_Normalize(range, value);
  if (fabsf(value - range->Value) < 0.000001f) return;
  struct Property *property = OBJ_FindLongProperty(object, ID_Range_Value);
  if (property) PROP_SetValue(property, &value);
}

static void
Range_StartChange(struct Object *object, struct Range *range)
{
  if (range->_isChanging) return;
  range->_isChanging = TRUE;
  struct Range_ValueChangeStartedEventArgs args = { .Value = range->Value };
  axPostMessageDataW(object, ID_Range_ValueChangeStarted, 0, &args, sizeof(args));
}

static void
Range_FinishChange(struct Object *object, struct Range *range)
{
  if (!range->_isChanging) return;
  range->_isChanging = FALSE;
  struct Range_ValueChangeFinishedEventArgs args = { .Value = range->Value };
  axPostMessageDataW(object, ID_Range_ValueChangeFinished, 0, &args, sizeof(args));
}

static void
Range_DrawRect(struct Node2D *view, struct Node2D_DrawForegroundEventArgs *draw,
               struct rect rect, struct color color, float radius)
{
  if (rect.width <= 0 || rect.height <= 0 || color.a <= 0) return;
  struct BrushShorthand brush = { .Color = color };
  struct ViewEntity entity = {0};
  Node2D_GetViewEntity(view, &entity, NULL, &brush);
  entity.bbox = BOX3_FromRect(rect);
  entity.radius = (struct vec4){ radius, radius, radius, radius };
  entity.material.color = color;
  entity.material.opacity = view->_opacity;
  entity.material.blendMode = BLEND_MODE_ALPHA;
  entity.material.texture = NULL;
  R_DrawEntity(draw->viewdef, &entity);
}

static void
Range_Draw(struct Object *object, struct Range *range,
           struct Node2D_DrawForegroundEventArgs *draw, bool_t thumb)
{
  struct Node2D *view = GetNode2D(object);
  struct rect bounds = view->_rect;
  float normalized = Range_NormalizedValue(range);
  float thumbSize = thumb ? MAX(0, MIN(range->ThumbSize, range->Orientation == kDirectionHorizontal
                                                        ? bounds.width : bounds.height)) : 0;
  float trackThickness = MAX(3, MIN(8, range->Orientation == kDirectionHorizontal
                                      ? bounds.height * 0.25f : bounds.width * 0.25f));
  struct rect track, fill, knob;
  if (range->Orientation == kDirectionVertical) {
    float start = bounds.y + bounds.height - thumbSize / 2;
    float span = MAX(0, bounds.height - thumbSize);
    float centerY = start - normalized * span;
    track = (struct rect){ bounds.x + (bounds.width - trackThickness) / 2,
                           bounds.y + thumbSize / 2, trackThickness, span };
    fill = (struct rect){ track.x, centerY, track.width,
                          MAX(0, track.y + track.height - centerY) };
    knob = (struct rect){ bounds.x + (bounds.width - thumbSize) / 2,
                          centerY - thumbSize / 2, thumbSize, thumbSize };
  } else {
    float start = bounds.x + thumbSize / 2;
    float span = MAX(0, bounds.width - thumbSize);
    float centerX = start + normalized * span;
    track = (struct rect){ start, bounds.y + (bounds.height - trackThickness) / 2,
                           span, trackThickness };
    fill = (struct rect){ track.x, track.y, MAX(0, centerX - track.x), track.height };
    knob = (struct rect){ centerX - thumbSize / 2,
                          bounds.y + (bounds.height - thumbSize) / 2, thumbSize, thumbSize };
  }
  Range_DrawRect(view, draw, track, range->TrackColor, trackThickness / 2);
  Range_DrawRect(view, draw, fill, range->FillColor, trackThickness / 2);
  if (thumb && thumbSize > 0) Range_DrawRect(view, draw, knob, range->ThumbColor, thumbSize / 2);
}

static void
Slider_SetFromPoint(struct Object *object, struct Range *range, float x, float y)
{
  struct Node2D *view = GetNode2D(object);
  struct vec3 local = Node2D_ToLocalPoint(view, x, y);
  float thumbSize = MAX(0, range->ThumbSize);
  float normalized;
  if (range->Orientation == kDirectionVertical) {
    float travel = MAX(1, Node2D_GetFrame(view, kBox3FieldHeight) - thumbSize);
    normalized = 1 - (local.y - thumbSize / 2) / travel;
  } else {
    float travel = MAX(1, Node2D_GetFrame(view, kBox3FieldWidth) - thumbSize);
    normalized = (local.x - thumbSize / 2) / travel;
  }
  normalized = MAX(0, MIN(1, normalized));
  Range_SetValue(object, range, range->MinimumValue +
                 (range->MaximumValue - range->MinimumValue) * normalized);
}

HANDLER(Slider, Object, Create)
{
  OBJ_SetStyle(hObject, OBJ_GetStyle(hObject) | OF_TABSTOP | OF_HOVERABLE);
  return FALSE;
}

HANDLER(Slider, Node2D, MeasureOverride)
{
  struct Range *range = GetRange(hObject);
  return range->Orientation == kDirectionVertical
    ? Layout_Return(pMeasureOverride, 32, 160)
    : Layout_Return(pMeasureOverride, 160, 32);
}

HANDLER(Slider, Node2D, DrawForeground)
{
  Range_Draw(hObject, GetRange(hObject), pDrawForeground, TRUE);
  return TRUE;
}

HANDLER(Slider, Node, LeftButtonDown)
{
  if (OBJ_GetFlags(hObject) & OF_DISABLED) return TRUE;
  struct Range *range = GetRange(hObject);
  OBJ_SetFocus(hObject);
  OBJ_SetFlags(hObject, OBJ_GetFlags(hObject) | OF_POINTER_CAPTURE);
  Range_StartChange(hObject, range);
  Slider_SetFromPoint(hObject, range, pLeftButtonDown->x, pLeftButtonDown->y);
  return TRUE;
}

HANDLER(Slider, Node, LeftButtonDragged)
{
  if (!(OBJ_GetFlags(hObject) & OF_POINTER_CAPTURE)) return FALSE;
  Slider_SetFromPoint(hObject, GetRange(hObject), pLeftButtonDragged->x, pLeftButtonDragged->y);
  return TRUE;
}

HANDLER(Slider, Node, LeftButtonUp)
{
  if (!(OBJ_GetFlags(hObject) & OF_POINTER_CAPTURE)) return FALSE;
  struct Range *range = GetRange(hObject);
  Slider_SetFromPoint(hObject, range, pLeftButtonUp->x, pLeftButtonUp->y);
  OBJ_SetFlags(hObject, OBJ_GetFlags(hObject) & ~OF_POINTER_CAPTURE);
  Range_FinishChange(hObject, range);
  return TRUE;
}

HANDLER(Slider, Node, KeyDown)
{
  struct Range *range = GetRange(hObject);
  float next = range->Value;
  float step = range->StepValue > 0 ? range->StepValue
                                     : (range->MaximumValue - range->MinimumValue) * 0.01f;
  switch (pKeyDown->keyCode) {
    case AX_KEY_HOME: next = range->MinimumValue; break;
    case AX_KEY_END: next = range->MaximumValue; break;
    case AX_KEY_LEFTARROW:
      if (range->Orientation == kDirectionVertical) return FALSE;
      next -= step; break;
    case AX_KEY_DOWNARROW:
      if (range->Orientation == kDirectionHorizontal) return FALSE;
      next -= step; break;
    case AX_KEY_RIGHTARROW:
      if (range->Orientation == kDirectionVertical) return FALSE;
      next += step; break;
    case AX_KEY_UPARROW:
      if (range->Orientation == kDirectionHorizontal) return FALSE;
      next += step; break;
    case AX_KEY_TAB: return FALSE;
    default: return FALSE;
  }
  Range_StartChange(hObject, range);
  Range_SetValue(hObject, range, next);
  Range_FinishChange(hObject, range);
  return TRUE;
}

HANDLER(Slider, Node, PointerCanceled)
{
  if (OBJ_GetFlags(hObject) & OF_POINTER_CAPTURE) {
    struct Range *range = GetRange(hObject);
    OBJ_SetFlags(hObject, OBJ_GetFlags(hObject) & ~OF_POINTER_CAPTURE);
    Range_FinishChange(hObject, range);
  }
  return FALSE;
}

HANDLER(Slider, Node, KillFocus)
{
  return Slider_PointerCanceled(hObject, pSlider, wParam, NULL);
}

HANDLER(Slider, Object, Detached)
{
  return Slider_PointerCanceled(hObject, pSlider, wParam, NULL);
}

HANDLER(ProgressBar, Object, Create)
{
  pProgressBar->_normalizingProgress = TRUE;
  pProgressBar->Progress = MAX(0, MIN(1, pProgressBar->Progress));
  pProgressBar->_normalizingProgress = FALSE;
  GetNode2D(hObject)->IgnoreHitTest = TRUE;
  return FALSE;
}

HANDLER(ProgressBar, Object, PropertyChanged)
{
  if (!pPropertyChanged->Property || pProgressBar->_normalizingProgress) return FALSE;
  uint32_t id = PROP_GetLongIdentifier(pPropertyChanged->Property);
  if (id == ID_ProgressBar_Orientation || id == ID_ProgressBar_TrackColor ||
      id == ID_ProgressBar_FillColor) {
    OBJ_SetDirty(hObject);
    return FALSE;
  }
  if (id != ID_ProgressBar_Progress) return FALSE;
  float progress = MAX(0, MIN(1, pProgressBar->Progress));
  if (progress != pProgressBar->Progress) {
    pProgressBar->_normalizingProgress = TRUE;
    struct Property *property = OBJ_FindLongProperty(hObject, ID_ProgressBar_Progress);
    if (property) PROP_SetValue(property, &progress);
    pProgressBar->_normalizingProgress = FALSE;
  }
  OBJ_SetDirty(hObject);
  return FALSE;
}

HANDLER(ProgressBar, Node2D, MeasureOverride)
{
  return pProgressBar->Orientation == kDirectionVertical
    ? Layout_Return(pMeasureOverride, 8, 120)
    : Layout_Return(pMeasureOverride, 120, 8);
}

HANDLER(ProgressBar, Node2D, DrawForeground)
{
  struct Node2D *view = GetNode2D(hObject);
  struct rect bounds = view->_rect;
  float progress = MAX(0, MIN(1, pProgressBar->Progress));
  float thickness = MAX(3, MIN(8, pProgressBar->Orientation == kDirectionHorizontal
                                  ? bounds.height * 0.5f : bounds.width * 0.5f));
  struct rect track, fill;
  if (pProgressBar->Orientation == kDirectionVertical) {
    track = (struct rect){ bounds.x + (bounds.width - thickness) / 2,
                           bounds.y, thickness, bounds.height };
    fill = (struct rect){ track.x, bounds.y + bounds.height * (1 - progress),
                          thickness, bounds.height * progress };
  } else {
    track = (struct rect){ bounds.x, bounds.y + (bounds.height - thickness) / 2,
                           bounds.width, thickness };
    fill = (struct rect){ bounds.x, track.y, bounds.width * progress, thickness };
  }
  Range_DrawRect(view, pDrawForeground, track, pProgressBar->TrackColor, thickness / 2);
  Range_DrawRect(view, pDrawForeground, fill, pProgressBar->FillColor, thickness / 2);
  return TRUE;
}
