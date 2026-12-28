#include <include/orca.h>

#include <UIKit/UIKit.h>
#include "Layout.h"

static void
Button_SetPointerInside(struct Object *object, struct Button *button, bool_t inside)
{
  if (button->_pointerInside == inside) return;
  button->_pointerInside = inside;
  if (button->_pressActive)
    axPostMessageW(object, inside ? ID_Button_Enter : ID_Button_Leave, 0, 0);
}

static void
Button_ClearPointerCapture(struct Object *object)
{
  OBJ_SetFlags(object, OBJ_GetFlags(object) & ~OF_POINTER_CAPTURE);
}

static void
Button_CancelPressTimer(struct Object *object, struct Button *button)
{
  if (button->_pressTimer > 0) {
    OBJ_CancelTimer(object, button->_pressTimer);
    button->_pressTimer = 0;
  }
}

struct Object *
_NextTabStop(struct Object *hObject);

HANDLER(TextBlock, Node2D, MeasureOverride);

HANDLER(Button, Node2D, MeasureOverride)
{
  TextBlock_MeasureOverride(hObject, GetTextBlock(hObject), wParam, pMeasureOverride);
  float width = pMeasureOverride->ResultWidth, height = pMeasureOverride->ResultHeight;
  FOR_EACH_LAYOUTABLE(child, hObject) {
    struct Size size = Layout_Measure(child, pMeasureOverride->Width, pMeasureOverride->Height);
    width = fmaxf(width, size.width);
    height = fmaxf(height, size.height);
  }
  return Layout_Return(pMeasureOverride, width, height);
}

HANDLER(Button, Node, LeftButtonDown)
{
  Button_CancelPressTimer(hObject, pButton);
  pButton->_pressActive = TRUE;
  pButton->_longPressed = FALSE;
  pButton->_pressCanceled = FALSE;
  OBJ_SetFocus(hObject);
  OBJ_SetFlags(hObject, OBJ_GetFlags(hObject) | OF_POINTER_CAPTURE);
  pButton->_pressTimer = OBJ_SetTimer(hObject, MAX(1, pButton->HoldInterval));
  pButton->_pointerInside = TRUE;
  axPostMessageW(hObject, ID_Button_Enter, 0, 0);
  axPostMessageW(hObject, ID_Button_Down, 0, 0);
  return FALSE;
}

HANDLER(Button, Object, Detached)
{
  Button_CancelPressTimer(hObject, pButton);
  Button_ClearPointerCapture(hObject);
  pButton->_pressActive = FALSE;
  pButton->_activationKey = 0;
  pButton->_pointerInside = FALSE;
  pButton->_pressCanceled = FALSE;
  pButton->_longPressed = FALSE;
  return FALSE;
}

HANDLER(Button, Node, LeftButtonUp)
{
  Button_CancelPressTimer(hObject, pButton);
  bool_t active = pButton->_pressActive;
  struct Node2D *view = GetNode2D(hObject);
  if (active && Node2D_GetFrame(view, kBox3FieldWidth) > 0 && Node2D_GetFrame(view, kBox3FieldHeight) > 0)
    Button_SetPointerInside(hObject, pButton, Node2D_ContainsPoint(view, pLeftButtonUp->x, pLeftButtonUp->y));
  bool_t clicked = (!active || pButton->_pointerInside) && !pButton->_pressCanceled && !pButton->_longPressed;
  if (active && !pButton->_pointerInside && !pButton->_pressCanceled)
    axPostMessageW(hObject, ID_Button_Cancel, 0, 0);
  if (active && pButton->_pointerInside) Button_SetPointerInside(hObject, pButton, FALSE);
  Button_ClearPointerCapture(hObject);
  pButton->_pressActive = FALSE;
  if (clicked) axPostMessageW(hObject, ID_Button_Click, 0, 0);
  if (clicked && pButton->Type == kButtonTypeSubmit) {
    axPostMessageW(hObject, ID_Form_Submit, 0, hObject);
  }
  pButton->_longPressed = FALSE;
  pButton->_pressCanceled = FALSE;
  return FALSE;
}

HANDLER(Button, Node, LeftButtonDragged)
{
  if (!pButton->_pressActive) return FALSE;
  Button_SetPointerInside(hObject, pButton,
    Node2D_ContainsPoint(GetNode2D(hObject), pLeftButtonDragged->x, pLeftButtonDragged->y));
  return FALSE;
}

HANDLER(Button, Node, MouseEnter)
{
  Button_SetPointerInside(hObject, pButton, TRUE);
  return FALSE;
}

HANDLER(Button, Node, PointerCanceled)
{
  if (pButton->_pressActive) {
    Button_CancelPressTimer(hObject, pButton);
    Button_ClearPointerCapture(hObject);
    Button_SetPointerInside(hObject, pButton, FALSE);
    pButton->_pressActive = FALSE;
    pButton->_pressCanceled = TRUE;
    axPostMessageW(hObject, ID_Button_Cancel, 0, 0);
  }
  return FALSE;
}

HANDLER(Button, Node, MouseLeave)
{
  Button_SetPointerInside(hObject, pButton, FALSE);
  return FALSE;
}

HANDLER(Button, Object, Timer)
{
  if (!pTimer || pTimer->timerId != pButton->_pressTimer || !pButton->_pressActive || !pButton->_pointerInside)
    return FALSE;
  Button_CancelPressTimer(hObject, pButton);
  Button_ClearPointerCapture(hObject);
  pButton->_pressActive = FALSE;
  pButton->_longPressed = TRUE;
  pButton->_pressCanceled = TRUE;
  axPostMessageW(hObject, ID_Button_LongPress, 0, 0);
  if (pButton->_pointerInside) {
    pButton->_pointerInside = FALSE;
    axPostMessageW(hObject, ID_Button_Leave, 0, 0);
  }
  axPostMessageW(hObject, ID_Button_Cancel, 0, 0);
  return TRUE;
}

// Colors, padding and alignment come from the default stylesheet.
HANDLER(Button, Object, Create)
{
  OBJ_SetStyle(hObject, OBJ_GetStyle(hObject) | OF_TABSTOP | OF_HOVERABLE);
  return FALSE;
}

HANDLER(Button, Node, KeyDown)
{
  if (pKeyDown->keyCode == AX_KEY_TAB) {
    OBJ_SetFocusWithReason(_NextTabStop(hObject), kFocusReasonFocusChainNavigation);
    return TRUE;
  }
  if (!pButton->_activationKey &&
      (pKeyDown->keyCode == AX_KEY_SPACE || pKeyDown->keyCode == AX_KEY_ENTER ||
       pKeyDown->keyCode == AX_KEY_KP_ENTER)) {
    pButton->_activationKey = pKeyDown->keyCode;
    axPostMessageW(hObject, ID_Button_Down, 0, 0);
    return TRUE;
  }
  return FALSE;
}

HANDLER(Button, Node, KeyUp)
{
  if (!pButton->_activationKey || pKeyUp->keyCode != pButton->_activationKey) return FALSE;
  pButton->_activationKey = 0;
  axPostMessageW(hObject, ID_Button_Click, 0, 0);
  if (pButton->Type == kButtonTypeSubmit) axPostMessageW(hObject, ID_Form_Submit, 0, hObject);
  return TRUE;
}

HANDLER(Button, Node, KillFocus)
{
  Button_PointerCanceled(hObject, pButton, wParam, NULL);
  if (pButton->_activationKey) {
    pButton->_activationKey = 0;
    axPostMessageW(hObject, ID_Button_Cancel, 0, 0);
  }
  return FALSE;
}
