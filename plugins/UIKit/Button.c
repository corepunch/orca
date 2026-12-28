#include <include/orca.h>

#include <UIKit/UIKit.h>
#include "Layout.h"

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
  pButton->_pointerInside = TRUE;
  pButton->_pressTimer = OBJ_SetTimer(hObject, MAX(1, pButton->HoldInterval));
  axPostMessageW(hObject, ID_Button_Down, 0, 0);
  return FALSE;
}

HANDLER(Button, Object, Detached)
{
  Button_CancelPressTimer(hObject, pButton);
  pButton->_pressActive = FALSE;
  pButton->_pressCanceled = FALSE;
  pButton->_longPressed = FALSE;
  return FALSE;
}

HANDLER(Button, Node, LeftButtonUp)
{
  Button_CancelPressTimer(hObject, pButton);
  bool_t clicked = !pButton->_pressCanceled && !pButton->_longPressed;
  pButton->_pressActive = FALSE;
  if (clicked) axPostMessageW(hObject, ID_Button_Click, 0, 0);
  if (clicked && pButton->Type == kButtonTypeSubmit) {
    axPostMessageW(hObject, ID_Form_Submit, 0, hObject);
  }
  pButton->_longPressed = FALSE;
  pButton->_pressCanceled = FALSE;
  return FALSE;
}

HANDLER(Button, Node, MouseEnter)
{
  pButton->_pointerInside = TRUE;
  axPostMessageW(hObject, ID_Button_Enter, 0, 0);
  return FALSE;
}

HANDLER(Button, Node, PointerCanceled)
{
  if (pButton->_pressActive) {
    Button_CancelPressTimer(hObject, pButton);
    pButton->_pressActive = FALSE;
    pButton->_pressCanceled = TRUE;
    axPostMessageW(hObject, ID_Button_Cancel, 0, 0);
  }
  return FALSE;
}

HANDLER(Button, Node, MouseLeave)
{
  pButton->_pointerInside = FALSE;
  axPostMessageW(hObject, ID_Button_Leave, 0, 0);
  return Button_PointerCanceled(hObject, pButton, wParam, NULL);
}

HANDLER(Button, Object, Timer)
{
  if (!pTimer || pTimer->timerId != pButton->_pressTimer || !pButton->_pressActive || !pButton->_pointerInside)
    return FALSE;
  Button_CancelPressTimer(hObject, pButton);
  pButton->_pressActive = FALSE;
  pButton->_longPressed = TRUE;
  pButton->_pressCanceled = TRUE;
  axPostMessageW(hObject, ID_Button_LongPress, 0, 0);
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
    _NextTabStop(hObject);
    return TRUE;
  } else {
    return FALSE;
  }
}
