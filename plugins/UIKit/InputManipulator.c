#include <UIKit/UIKit.h>
#include "UIKit_message.h"
#include "Layout.h"
#include <math.h>

enum { GestureIdle, GesturePressed, GestureHeld, GesturePan, GestureDrag };

bool_t
InputManipulator_Captures(struct Object *object, uint32_t message)
{
  struct InputManipulator *gesture = GetInputManipulator(object);
  if (!gesture || !gesture->_phase) return FALSE;
  return message == kEventLeftButtonDragged || message == kEventLeftButtonUp;
}

#define POINTER_EVENT(name) _SendMessage(hObject, InputManipulator, name, \
  .x = gesture->_x, .y = gesture->_y, .clickCount = gesture->_clicks)
#define KEY_EVENT(name) _SendMessage(hObject, InputManipulator, name, .keyCode = gesture->_key)

static void
GestureStopTimer(struct Object *object, struct InputManipulator *gesture)
{
  if (gesture->_timer) OBJ_CancelTimer(object, gesture->_timer);
  gesture->_timer = 0;
}

static bool_t
GestureNavigationKey(int key)
{
  return key == AX_KEY_LEFTARROW || key == AX_KEY_RIGHTARROW ||
         key == AX_KEY_UPARROW || key == AX_KEY_DOWNARROW || key == AX_KEY_TAB;
}

static void
GestureCancelKey(struct Object *hObject, struct InputManipulator *gesture)
{
  if (!gesture->_key) return;
  KEY_EVENT(KeyCanceled);
  if (GestureNavigationKey(gesture->_key)) KEY_EVENT(KeyNavigationCanceled);
  gesture->_key = 0;
}

static void
GestureCancelClicks(struct Object *hObject, struct InputManipulator *gesture)
{
  if (gesture->_clicks) POINTER_EVENT(MultiClickCanceled);
  gesture->_clicks = 0;
}

static void
GestureBoundary(struct Object *hObject, struct InputManipulator *gesture, bool_t inside)
{
  if (!gesture->_phase || inside == gesture->_inside) return;
  gesture->_inside = inside;
  if (gesture->_phase == GesturePressed) {
    if (inside) POINTER_EVENT(ClickEnter);
    else {
      GestureStopTimer(hObject, gesture);
      POINTER_EVENT(ClickLeave);
    }
  }
  if (gesture->_panning) {
    if (inside) POINTER_EVENT(PanEntered);
    else POINTER_EVENT(PanLeft);
  }
}

static void
GestureMove(struct Object *object, struct InputManipulator *gesture, float x, float y)
{
  gesture->_x = x;
  gesture->_y = y;
  struct Node2D *node = GetNode2D(object);
  // Before layout, synthetic presses have only the explicit enter/leave events.
  if (node && Node2D_GetFrame(node, kBox3FieldWidth) > 0 &&
      Node2D_GetFrame(node, kBox3FieldHeight) > 0)
    GestureBoundary(object, gesture, Node2D_ContainsPoint(node, x, y));
}

static void
GestureCancel(struct Object *hObject, struct InputManipulator *gesture)
{
  GestureStopTimer(hObject, gesture);
  int phase = gesture->_phase;
  bool_t pan = gesture->_panning;
  gesture->_panning = FALSE;
  gesture->_phase = GestureIdle;
  if (pan) POINTER_EVENT(PanCanceled);
  switch (phase) {
    case GesturePressed:
      if (gesture->_inside) POINTER_EVENT(ClickLeave);
      POINTER_EVENT(ClickCanceled);
      break;
    case GestureHeld: POINTER_EVENT(LongPressCanceled); break;
    case GestureDrag: POINTER_EVENT(DragAndDropCanceled); break;
  }
  GestureCancelClicks(hObject, gesture);
}

HANDLER(InputManipulator, Object, Start)
{
  OBJ_SetFlags(hObject, OBJ_GetFlags(hObject) | OF_HOVERABLE);
  return FALSE;
}

HANDLER(InputManipulator, Object, Detached)
{
  GestureCancel(hObject, pInputManipulator);
  GestureCancelKey(hObject, pInputManipulator);
  return FALSE;
}

HANDLER(InputManipulator, Node, KillFocus)
{
  GestureCancel(hObject, pInputManipulator);
  GestureCancelKey(hObject, pInputManipulator);
  return FALSE;
}

HANDLER(InputManipulator, Node, PointerCanceled)
{
  GestureCancel(hObject, pInputManipulator);
  return FALSE;
}

HANDLER(InputManipulator, Node, MouseEnter)
{
  GestureBoundary(hObject, pInputManipulator, TRUE);
  return FALSE;
}

HANDLER(InputManipulator, Node, MouseLeave)
{
  GestureBoundary(hObject, pInputManipulator, FALSE);
  return FALSE;
}

HANDLER(InputManipulator, Node, LeftButtonDown)
{
  struct InputManipulator *gesture = pInputManipulator;
  if (!pLeftButtonDown) return FALSE;
  if (gesture->_phase) GestureCancel(hObject, gesture);
  GestureStopTimer(hObject, gesture);
  gesture->_x = pLeftButtonDown->x;
  gesture->_y = pLeftButtonDown->y;
  gesture->_startX = gesture->_x;
  gesture->_startY = gesture->_y;
  gesture->_phase = GesturePressed;
  gesture->_inside = TRUE;
  gesture->_panning = FALSE;
  if (gesture->HoldInterval > 0) gesture->_timer = OBJ_SetTimer(hObject, gesture->HoldInterval);
  POINTER_EVENT(ClickBegin);
  if (gesture->_phase == GesturePressed) POINTER_EVENT(ClickEnter);
  return FALSE;
}

HANDLER(InputManipulator, Object, Timer)
{
  struct InputManipulator *gesture = pInputManipulator;
  if (!pTimer || !gesture->_timer || pTimer->timerId != gesture->_timer) return FALSE;
  GestureStopTimer(hObject, gesture);
  GestureCancelClicks(hObject, gesture);
  if (gesture->_phase == GesturePressed) {
    gesture->_phase = gesture->DragEnabled ? GestureDrag : GestureHeld;
    if (gesture->_panning) {
      gesture->_panning = FALSE;
      POINTER_EVENT(PanCanceled);
    }
    POINTER_EVENT(ClickLeave);
    POINTER_EVENT(ClickCanceled);
    if (gesture->DragEnabled) POINTER_EVENT(DragAndDropStarted);
    else POINTER_EVENT(LongPress);
  }
  return TRUE;
}

HANDLER(InputManipulator, Node, LeftButtonDragged)
{
  struct InputManipulator *gesture = pInputManipulator;
  if (!pLeftButtonDragged || !gesture->_phase) return FALSE;
  gesture->_x = pLeftButtonDragged->x;
  gesture->_y = pLeftButtonDragged->y;
  if (gesture->_phase == GesturePressed && gesture->PanEnabled) {
    float dx = gesture->_x - gesture->_startX;
    float dy = gesture->_y - gesture->_startY;
    bool_t crossedX = gesture->RecognitionThreshold.x >= 0 && fabsf(dx) >= gesture->RecognitionThreshold.x;
    bool_t crossedY = gesture->RecognitionThreshold.y >= 0 && fabsf(dy) >= gesture->RecognitionThreshold.y;
    if (crossedX || crossedY) {
      GestureStopTimer(hObject, gesture);
      gesture->_phase = GesturePan;
      gesture->_panning = TRUE;
      if (gesture->_inside) POINTER_EVENT(ClickLeave);
      POINTER_EVENT(ClickCanceled);
      GestureCancelClicks(hObject, gesture);
      POINTER_EVENT(PanStarted);
    }
  }
  struct Node2D *node = GetNode2D(hObject);
  if ((gesture->_phase == GesturePressed || gesture->_phase == GesturePan) && node &&
      Node2D_GetFrame(node, kBox3FieldWidth) > 0 && Node2D_GetFrame(node, kBox3FieldHeight) > 0)
    GestureBoundary(hObject, gesture, Node2D_ContainsPoint(node, gesture->_x, gesture->_y));
  if (gesture->_phase == GesturePan) {
    POINTER_EVENT(PanMoved);
  }
  if (gesture->_phase == GestureDrag) POINTER_EVENT(DragAndDropMoved);
  return FALSE;
}

HANDLER(InputManipulator, Node, LeftButtonUp)
{
  struct InputManipulator *gesture = pInputManipulator;
  if (!pLeftButtonUp || !gesture->_phase) return FALSE;
  GestureStopTimer(hObject, gesture);
  GestureMove(hObject, gesture, pLeftButtonUp->x, pLeftButtonUp->y);
  int phase = gesture->_phase;
  bool_t pan = gesture->_panning;
  gesture->_panning = FALSE;
  gesture->_phase = GestureIdle;
  if (pan) POINTER_EVENT(PanFinished);
  if (phase == GestureDrag) POINTER_EVENT(DragAndDropFinished);
  if (phase == GesturePressed) {
    if (!gesture->_inside) {
      POINTER_EVENT(ClickCanceled);
      GestureCancelClicks(hObject, gesture);
      return FALSE;
    }
    POINTER_EVENT(ClickLeave);
    gesture->_clicks++;
    if (gesture->_clicks < gesture->ClickCount) {
      gesture->_timer = OBJ_SetTimer(hObject, gesture->ClickInterval);
      if (gesture->SendIntermediateClicks) POINTER_EVENT(IntermediateClick);
    } else {
      if (gesture->ClickCount > 1) POINTER_EVENT(MultiClick);
      else POINTER_EVENT(Click);
      gesture->_clicks = 0;
    }
  }
  return FALSE;
}

HANDLER(InputManipulator, Node, KeyDown)
{
  struct InputManipulator *gesture = pInputManipulator;
  if (!pKeyDown || !pKeyDown->keyCode) return FALSE;
  if (gesture->_key != pKeyDown->keyCode) GestureCancelKey(hObject, gesture);
  gesture->_key = pKeyDown->keyCode;
  KEY_EVENT(KeyPressed);
  if (GestureNavigationKey(gesture->_key)) KEY_EVENT(KeyNavigationStarted);
  return FALSE;
}

HANDLER(InputManipulator, Node, KeyUp)
{
  struct InputManipulator *gesture = pInputManipulator;
  if (!pKeyUp || !gesture->_key || pKeyUp->keyCode != gesture->_key) return FALSE;
  KEY_EVENT(KeyReleased);
  if (GestureNavigationKey(gesture->_key)) KEY_EVENT(KeyNavigationFinished);
  gesture->_key = 0;
  return FALSE;
}

#undef POINTER_EVENT
#undef KEY_EVENT
