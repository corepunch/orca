#include "Layout.h"
#include <UIKit/UIKit.h>
#include "UIKit_message.h"

static float
Pinch_ClampZoom(struct Node2D const *node, float zoom)
{
  float min = isfinite(node->MinZoom) && node->MinZoom > 0 ? node->MinZoom : 1;
  float max = isfinite(node->MaxZoom) ? MAX(min, node->MaxZoom) : min;
  return isfinite(zoom) ? MAX(min, MIN(max, zoom)) : min;
}

void
UI_UpdateZoom(struct Object *object, struct Node2D *node)
{
  float zoom = Pinch_ClampZoom(node, node->Zoom);
  if (node->Zoom != zoom) {
    PROP_SetValue(OBJ_FindLongProperty(object, ID_Node2D_Zoom), &zoom);
    return;
  }
  if (node->_lastZoom == zoom) return;
  node->_lastZoom = zoom;
  OBJ_SetDirty(object);
  struct Node2D_ScrollZoomedEventArgs args = { .Zoom = zoom };
  axPostMessageDataW(object, ID_Node2D_ScrollZoomed, 0, &args, sizeof(args));
}

/* Apply the incremental transform in viewport coordinates. The same point of
   the content should be under the fingers before and after each update. */
static void
Pinch_Transform(struct Object *object, struct Node2D *node, struct vec2 from,
                struct vec2 to, float scale, float angle)
{
  float zoom = Pinch_ClampZoom(node, scale);
  float ratio = zoom / node->Zoom;
  float x = from.x - node->ContentOffset.x, y = from.y - node->ContentOffset.y;
  float c = cosf(angle) * ratio, s = sinf(angle) * ratio;
  struct vec2 offset = { to.x - c * x + s * y, to.y - s * x - c * y };
  if (zoom != node->Zoom) PROP_SetValue(OBJ_FindLongProperty(object, ID_Node2D_Zoom), &zoom);
  if (angle) {
    float rotation = node->ContentRotation + angle * (180.0f / M_PI);
    PROP_SetValue(OBJ_FindLongProperty(object, ID_Node2D_ContentRotation), &rotation);
  }
  if (offset.x != node->ContentOffset.x || offset.y != node->ContentOffset.y)
    PROP_SetValue(OBJ_FindLongProperty(object, ID_Node2D_ContentOffset), &offset);
}

HANDLER(Node2D, Node2D, ZoomTo)
{
  struct vec2 anchor = { pZoomTo->X, pZoomTo->Y };
  Pinch_Transform(hObject, pNode2D, anchor, anchor, pZoomTo->Zoom, 0);
  return TRUE;
}

static struct vec2
Pinch_LocalPoint(struct Node2D *node, struct vec2 point)
{
  struct vec3 local = Node2D_ToLocalPoint(node, point.x, point.y);
  return (struct vec2){ local.x, local.y };
}

#define POST_PINCH(name) do { \
  struct PinchManipulator_##name##EventArgs args = { \
    .X = pinch->_center.x, .Y = pinch->_center.y, .Scale = pinch->_scale, .Rotation = pinch->_angle, \
    .ManipulatorPoint = pinch->_center, .HitTestPoint = Pinch_LocalPoint(node, pinch->_center) }; \
  axPostMessageDataW(object, ID_PinchManipulator_##name, 0, &args, sizeof(args)); \
} while (0)

#define POST_PINCH_MOVED(delta, scale, rotation) do { \
  struct PinchManipulator_PinchMovedEventArgs args = { \
    .X = pinch->_center.x, .Y = pinch->_center.y, .Scale = pinch->_scale, .Rotation = pinch->_angle, \
    .PinchPositionDelta = delta, .PinchScale = scale, .PinchRotation = rotation, \
    .ManipulatorPoint = pinch->_center, .HitTestPoint = Pinch_LocalPoint(node, pinch->_center) }; \
  axPostMessageDataW(object, ID_PinchManipulator_PinchMoved, 0, &args, sizeof(args)); \
} while (0)

void
UI_Pinch(struct Object *object, ax_gesture_t const *gesture)
{
  struct Node2D *node = GetNode2D(object);
  struct PinchManipulator *pinch = GetPinchManipulator(object);
  if (!node) return;
  if (!pinch && gesture->phase == AX_GESTURE_UPDATE && node->ZoomEnabled) {
    struct vec3 from = Node2D_ToLocalPoint(node, gesture->previous_x, gesture->previous_y);
    struct vec3 to = Node2D_ToLocalPoint(node, gesture->x, gesture->y);
    Pinch_Transform(object, node, (struct vec2){from.x, from.y}, (struct vec2){to.x, to.y},
                    node->Zoom * gesture->scale, gesture->rotation);
    return;
  }
  if (!pinch) return;
  if (gesture->phase == AX_GESTURE_BEGIN) {
    pinch->_active = TRUE;
    pinch->_recognized = FALSE;
    pinch->_scale = 1;
    pinch->_angle = 0;
    pinch->_center = (struct vec2){ gesture->x, gesture->y };
    pinch->_startCenter = pinch->_center;
    POST_PINCH(PinchStarted);
  } else if (pinch->_active && gesture->phase == AX_GESTURE_UPDATE) {
    bool_t recognizedBefore = pinch->_recognized;
    struct vec2 previousCenter = pinch->_center;
    pinch->_center = (struct vec2){ gesture->x, gesture->y };
    pinch->_scale *= gesture->scale;
    pinch->_angle += gesture->rotation;
    if (!pinch->_recognized && (fabsf(pinch->_scale - 1) >= pinch->ScaleThreshold ||
                                fabsf(pinch->_angle) >= pinch->RotationThreshold))
      pinch->_recognized = TRUE;
    if (pinch->_recognized) {
      float scale = recognizedBefore ? gesture->scale : pinch->_scale;
      float angle = recognizedBefore ? gesture->rotation : pinch->_angle;
      if (node->ZoomEnabled) {
        struct vec2 fromCenter = recognizedBefore ? previousCenter : pinch->_startCenter;
        struct vec3 from = Node2D_ToLocalPoint(node, fromCenter.x, fromCenter.y);
        struct vec3 to = Node2D_ToLocalPoint(node, pinch->_center.x, pinch->_center.y);
        Pinch_Transform(object, node, (struct vec2){from.x, from.y}, (struct vec2){to.x, to.y},
                        node->Zoom * scale, pinch->RotationEnabled ? angle : 0);
      }
      POST_PINCH_MOVED(((struct vec2){pinch->_center.x - previousCenter.x,
                                      pinch->_center.y - previousCenter.y}),
                       gesture->scale, gesture->rotation);
    }
  } else if (pinch->_active) {
    pinch->_active = FALSE;
    if (gesture->phase == AX_GESTURE_END && pinch->_recognized) POST_PINCH(PinchFinished);
    else POST_PINCH(PinchCanceled);
  }
}

#undef POST_PINCH
#undef POST_PINCH_MOVED

HANDLER(PinchManipulator, Object, Detached)
{
  UI_Pinch(hObject, &(ax_gesture_t){ .phase = AX_GESTURE_CANCEL });
  return FALSE;
}

HANDLER(PinchManipulator, Node, KillFocus)
{
  UI_Pinch(hObject, &(ax_gesture_t){ .phase = AX_GESTURE_CANCEL });
  return FALSE;
}
