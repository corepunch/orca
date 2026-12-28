#include <include/orca.h>
#include <source/core/core_local.h>
#include "SelectionControl.h"

#include <UIKit/UIKit.h>
#include <plugins/UIKit/UIKit_message.h>

struct Object *
_NextTabStop(struct Object *hObject);

static void
RadioButton_SetChecked(struct Object *object,
                       struct RadioButton *button,
                       bool_t checked)
{
  if (!object || !button)
    return;

  button->IsChecked = checked;

  SelectionControl_SetState(object, checked, FALSE);
}

/* The group property setter synchronizes siblings before the queued event. */
static void
RadioButton_SyncGroup(struct Object *object, struct RadioButton *button)
{
  struct Object *group = OBJ_GetParent(object);
  if (!group)
    return;

  struct RadioGroup *rg = GetRadioGroup(group);
  if (!rg) return;

  bool_t matches = rg->SelectedValue && button->Value &&
                   !strcmp(rg->SelectedValue, button->Value);
  if (button->IsChecked ? matches : !matches) return;

  /* Capture old value before the property setter frees it. */
  char *oldValue = rg->SelectedValue ? strdup(rg->SelectedValue) : NULL;

  /* Update SelectedValue through the property API so the previous string is
     freed correctly, the new value is strdup'd, and Object.PropertyChanged
     fires on the group (which calls RadioGroup_SyncToSelectedValue to clear
     sibling buttons). */
  struct Property *prop = OBJ_FindLongProperty(group, ID_RadioGroup_SelectedValue);
  if (prop)
    PROP_SetStringValue(prop, button->IsChecked ? button->Value : NULL);

  struct RadioGroup_SelectionChangedEventArgs args = {
    .SelectedValue = rg->SelectedValue,
    .OldValue      = oldValue,
  };
  axPostMessageDataW(group, ID_RadioGroup_SelectionChanged, 0, &args, sizeof(args));
  /* Reflected string fields are copied by axPostMessageDataW. */
  free(oldValue);
}

static bool_t
RadioButton_Select(struct Object *object, struct RadioButton *button)
{
  if (!SelectionControl_IsEnabled(object) || button->IsChecked) return TRUE;
  bool_t checked = TRUE;
  struct Property *property = OBJ_FindLongProperty(object, ID_RadioButton_IsChecked);
  if (property) PROP_SetValue(property, &checked);
  return TRUE;
}

static struct Object *
RadioButton_FindSibling(struct Object *object, bool_t forward)
{
  struct Object *group = OBJ_GetParent(object);
  if (!group || !GetRadioGroup(group))
    return NULL;

  struct Object *first = NULL;
  struct Object *last = NULL;
  struct Object *previous = NULL;
  bool_t seenCurrent = FALSE;

  FOR_EACH_OBJECT(child, group) {
    if (!GetRadioButton(child) || !SelectionControl_IsEnabled(child)) continue;
    if (!first) first = child;

    if (forward && seenCurrent)
      return child;
    if (child == object) {
      if (!forward && previous)
        return previous;
      seenCurrent = TRUE;
    }

    previous = child;
    last = child;
  }

  return forward ? first : last;
}

static void
RadioButton_SyncToGroupSelection(struct Object *hObject, struct RadioButton *pRadioButton)
{
  struct Object *group = OBJ_GetParent(hObject);
  if (!group) return;
  struct RadioGroup *rg = GetRadioGroup(group);
  if (!rg) return;
  if (!rg->SelectedValue) {
    if (pRadioButton->IsChecked) RadioButton_SyncGroup(hObject, pRadioButton);
    return;
  }

  bool_t should_be_checked = pRadioButton->Value &&
                             !strcmp(pRadioButton->Value, rg->SelectedValue);
  if (pRadioButton->IsChecked != should_be_checked) {
    struct Property *property = OBJ_FindLongProperty(hObject, ID_RadioButton_IsChecked);
    if (property) PROP_SetValue(property, &should_be_checked);
  }
}

HANDLER(RadioButton, Object, Create)
{
  SelectionControl_Build(hObject, "radio-button", FALSE);
  struct Property *prop = OBJ_FindLongProperty(hObject, ID_RadioButton_IsChecked);
  if (prop) PROP_SetFlag(prop, PF_USED_IN_TRIGGER);

  RadioButton_SetChecked(hObject, pRadioButton, pRadioButton->IsChecked);
  return FALSE;
}

HANDLER(RadioButton, Object, Attached)
{
  RadioButton_SyncToGroupSelection(hObject, pRadioButton);
  return FALSE;
}

HANDLER(RadioButton, Object, PropertyChanged)
{
  if (!pPropertyChanged->Property)
    return FALSE;

  if (PROP_GetLongIdentifier(pPropertyChanged->Property) == ID_RadioButton_Value) {
    if (pRadioButton->IsChecked)
      RadioButton_SyncGroup(hObject, pRadioButton);
    else
      RadioButton_SyncToGroupSelection(hObject, pRadioButton);
    return FALSE;
  }

  if (PROP_GetLongIdentifier(pPropertyChanged->Property) == ID_RadioButton_IsChecked) {
    RadioButton_SetChecked(hObject, pRadioButton, pRadioButton->IsChecked);
    RadioButton_SyncGroup(hObject, pRadioButton);
  }

  return FALSE;
}

HANDLER(RadioButton, Node, LeftButtonUp)
{
  OBJ_SetFlags(hObject, OBJ_GetFlags(hObject) & ~OF_SELECTED);
  return RadioButton_Select(hObject, pRadioButton);
}

HANDLER(RadioButton, Node, KeyDown)
{
  if (!SelectionControl_IsEnabled(hObject)) return TRUE;
  switch (pKeyDown->keyCode) {
    case AX_KEY_SPACE:
    case AX_KEY_ENTER:
    case AX_KEY_KP_ENTER:
      return RadioButton_Select(hObject, pRadioButton);
    case AX_KEY_RIGHTARROW:
    case AX_KEY_DOWNARROW: {
      struct Object *next = RadioButton_FindSibling(hObject, TRUE);
      if (next) {
        OBJ_SetFocusWithReason(next, kFocusReasonFocusChainNavigation);
        return RadioButton_Select(next, GetRadioButton(next));
      }
      return TRUE;
    }
    case AX_KEY_LEFTARROW:
    case AX_KEY_UPARROW: {
      struct Object *previous = RadioButton_FindSibling(hObject, FALSE);
      if (previous) {
        OBJ_SetFocusWithReason(previous, kFocusReasonFocusChainNavigation);
        return RadioButton_Select(previous, GetRadioButton(previous));
      }
      return TRUE;
    }
    case AX_KEY_TAB:
      OBJ_SetFocusWithReason(_NextTabStop(hObject), kFocusReasonFocusChainNavigation);
      return TRUE;
    default:
      return FALSE;
  }
}

