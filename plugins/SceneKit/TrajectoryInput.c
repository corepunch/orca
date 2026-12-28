#include <SceneKit/SceneKit.h>
#include <plugins/UIKit/Layout.h>
#include <math.h>

static int
Trajectory_ItemCount(struct Object *object)
{
  int count = 0;
  FOR_EACH_OBJECT(child, object) if (GetNode3D(child)) count++;
  return count;
}

static float
Trajectory_SetPosition(struct Object *object, struct TrajectoryList3D *list, float position)
{
  int count = Trajectory_ItemCount(object);
  if (!count || !isfinite(position)) return -1;
  if (list->Looping) {
    position = fmodf(position, count);
    if (position < 0) position += count;
  } else position = CLAMP(position, 0, count - 1);
  PROP_SetValue(OBJ_FindLongProperty(object, ID_TrajectoryList3D_SelectedItemIndex), &position);
  return position;
}

HANDLER(TrajectoryList3D, TrajectoryList3D, ScrollToItem)
{
  int index = (int)Trajectory_SetPosition(hObject, pTrajectoryList3D, pScrollToItem->Index);
  if (index == pTrajectoryList3D->TargetIndex) return TRUE;
  struct Object *target = NULL;
  int i = 0;
  FOR_EACH_OBJECT(child, hObject) {
    if (GetNode3D(child) && i++ == index) { target = child; break; }
  }
  PROP_SetValue(OBJ_FindLongProperty(hObject, ID_TrajectoryList3D_TargetIndex), &index);
  struct TrajectoryList3D_TargetChangedEventArgs args = { .Index = index, .Item = target, .ItemIndex = index };
  axPostMessageDataW(hObject, ID_TrajectoryList3D_TargetChanged, 0, &args, sizeof(args));
  return TRUE;
}

// Resolve the target again after each event so reloading the scene during
// a drag cannot leave a dangling pointer.
static struct Object *
Trajectory_Target(struct Object *viewport, struct Viewport3D *view)
{
  if (!view->TrajectoryTarget || !*view->TrajectoryTarget) return NULL;
  struct Object *object = OBJ_FindByPath(viewport, view->TrajectoryTarget);
  return GetTrajectoryList3D(object) ? object : NULL;
}

HANDLER(Viewport3D, Node, LeftButtonDown)
{
  struct Object *target = Trajectory_Target(hObject, pViewport3D);
  if (!target || !Trajectory_ItemCount(target)) return FALSE;
  struct vec3 local = Node2D_ToLocalPoint(GetNode2D(hObject), pLeftButtonDown->x, pLeftButtonDown->y);
  pViewport3D->_dragOrigin = (struct vec2){ local.x, local.y };
  pViewport3D->_dragIndex = GetTrajectoryList3D(target)->SelectedItemIndex;
  pViewport3D->_dragTargetID = OBJ_GetUniqueID(target);
  OBJ_SetFocus(hObject);
  OBJ_SetFlags(hObject, OBJ_GetFlags(hObject) | OF_POINTER_CAPTURE);
  return TRUE;
}

static void
Trajectory_EndDrag(struct Object *object, struct Viewport3D *view)
{
  view->_dragTargetID = 0;
  OBJ_SetFlags(object, OBJ_GetFlags(object) & ~OF_POINTER_CAPTURE);
}

static bool_t
Trajectory_Drag(struct Object *object, struct Viewport3D *view, float x, float y, bool_t release)
{
  if (!view->_dragTargetID) return FALSE;
  struct Object *target = Trajectory_Target(object, view);
  if (!target || view->_dragTargetID != OBJ_GetUniqueID(target)) {
    Trajectory_EndDrag(object, view);
    return FALSE;
  }
  struct TrajectoryList3D *list = GetTrajectoryList3D(target);
  struct vec3 local = Node2D_ToLocalPoint(GetNode2D(object), x, y);
  struct vec2 axis = list->ScrollAxis;
  float length = hypotf(axis.x, axis.y);
  if (length <= 0) { axis.x = 1; length = 1; }
  float travel = (view->_dragOrigin.x - local.x) * axis.x + (view->_dragOrigin.y - local.y) * axis.y;
  float position = view->_dragIndex + travel / (length * MAX(1, list->DragDistance));
  if (release) {
    Trajectory_EndDrag(object, view);
    _SendMessage(target, TrajectoryList3D, ScrollToItem, .Index = (int)roundf(position));
  } else Trajectory_SetPosition(target, list, position);
  return TRUE;
}

HANDLER(Viewport3D, Node, LeftButtonDragged)
{
  return Trajectory_Drag(hObject, pViewport3D, pLeftButtonDragged->x, pLeftButtonDragged->y, FALSE);
}

HANDLER(Viewport3D, Node, LeftButtonUp)
{
  return Trajectory_Drag(hObject, pViewport3D, pLeftButtonUp->x, pLeftButtonUp->y, TRUE);
}

HANDLER(Viewport3D, Node, PointerCanceled)
{
  if (!pViewport3D->_dragTargetID) return FALSE;
  struct Object *target = Trajectory_Target(hObject, pViewport3D);
  if (target && OBJ_GetUniqueID(target) == pViewport3D->_dragTargetID)
    Trajectory_SetPosition(target, GetTrajectoryList3D(target), pViewport3D->_dragIndex);
  Trajectory_EndDrag(hObject, pViewport3D);
  return FALSE;
}

HANDLER(Viewport3D, Object, Detached)
{
  return Viewport3D_PointerCanceled(hObject, pViewport3D, wParam, NULL);
}

HANDLER(Viewport3D, Node, KillFocus)
{
  return Viewport3D_PointerCanceled(hObject, pViewport3D, wParam, NULL);
}

HANDLER(Viewport3D, Node, KeyDown)
{
  struct Object *target = Trajectory_Target(hObject, pViewport3D);
  if (!target) return FALSE;
  int index = (int)roundf(GetTrajectoryList3D(target)->SelectedItemIndex);
  switch (pKeyDown->keyCode) {
    case AX_KEY_LEFTARROW: case AX_KEY_UPARROW: index--; break;
    case AX_KEY_RIGHTARROW: case AX_KEY_DOWNARROW: index++; break;
    default: return FALSE;
  }
  return _SendMessage(target, TrajectoryList3D, ScrollToItem, .Index = index);
}
