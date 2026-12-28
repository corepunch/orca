#include "object_internal.h"
#include "source/core/property/property_internal.h"

static bool_t focus_change_active;
static void _SetFocusWithReason(struct Object *pobj, enum FocusReason reason, bool_t immediate);

static void
_ClearHiddenFocus(void)
{
  if (focus_change_active) return;
  focus_change_active = TRUE;
  _SetFocusWithReason(NULL, kFocusReasonHidden, FALSE);
  focus_change_active = FALSE;
}

void CORE_SetKeyboardNavigation(bool_t enabled)
{
  if (core.keyboardNavigation == enabled) return;
  core.keyboardNavigation = enabled;
  if (core.focus)
    _SendMessage(core.focus, StyleController, ThemeChanged, .recursive = TRUE);
}

static void
_NotifyFocusScopes(struct Object *node, struct Object *other, uint32_t message,
                   enum FocusReason reason, bool_t immediate)
{
  for (; node; node = node->parent) {
    struct Node *scope = GetNode(node);
    if (scope) {
      if (!scope->IsFocusScope) continue;
    } else {
      // Screens and popups carry Node properties as attached properties.
      struct Property *attached = OBJ_FindLongProperty(node, ID_Node_IsFocusScope);
      bool_t const *enabled = attached ? PROP_GetValue(attached) : NULL;
      if (!enabled || !*enabled) continue;
    }
    for (struct Object *it = other; it; it = it->parent)
      if (it == node) return;
    struct Node_FocusEnteredScopeEventArgs args = { .FocusReason = reason };
    if (message == ID_Node_FocusLeftScope) {
      struct Node_FocusLeftScopeEventArgs left = { .FocusReason = reason };
      if (immediate) OBJ_SendMessageW(node, message, 0, &left);
      else axPostMessageDataW(node, message, 0, &left, sizeof(left));
    } else {
      if (immediate) OBJ_SendMessageW(node, message, 0, &args);
      else axPostMessageDataW(node, message, 0, &args, sizeof(args));
    }
  }
}

static void
_SetFocusWithReason(struct Object *pobj, enum FocusReason reason, bool_t immediate)
{
  if (core.focus == pobj || (pobj && (pobj->flags & OF_NOACTIVATE)))
    return;
  struct Object *previous = core.focus;
  if (previous && OBJ_IsHidden(previous)) reason = kFocusReasonHidden;
  bool_t wasChanging = focus_change_active;
  focus_change_active = TRUE;
  if (previous) _SendMessage(previous, Node, AboutToLoseFocus, .FocusReason = reason);
  if (pobj) _SendMessage(pobj, Node, AboutToGainFocus, .FocusReason = reason);
  core.focus = pobj;
  _NotifyFocusScopes(previous, pobj, ID_Node_FocusLeftScope, reason, immediate);
  _NotifyFocusScopes(pobj, previous, ID_Node_FocusEnteredScope, reason, immediate);
  if (previous) {
    struct Node_KillFocusEventArgs args = { .Successor = pobj, .FocusReason = reason };
    if (immediate) OBJ_SendMessageW(previous, ID_Node_KillFocus, 0, &args);
    else axPostMessageDataW(previous, ID_Node_KillFocus, 0, &args, sizeof(args));
    _SendMessage(previous, StyleController, ThemeChanged, .recursive = TRUE);
  }
  if (pobj) {
    struct Node_SetFocusEventArgs args = { .Previous = previous, .FocusReason = reason };
    if (immediate) OBJ_SendMessageW(pobj, ID_Node_SetFocus, 0, &args);
    else axPostMessageDataW(pobj, ID_Node_SetFocus, 0, &args, sizeof(args));
    _SendMessage(pobj, StyleController, ThemeChanged, .recursive = TRUE);
  }
  focus_change_active = wasChanging;
}

void OBJ_SetFocusWithReason(struct Object *pobj, enum FocusReason reason)
{
  _SetFocusWithReason(pobj, reason, FALSE);
}

void OBJ_ClearFocusForDetach(void)
{
  _SetFocusWithReason(NULL, kFocusReasonScopeDetached, TRUE);
}

void OBJ_SetFocus(struct Object *pobj)
{
  OBJ_SetFocusWithReason(pobj, kFocusReasonForce);
}

struct Object *
core_GetFocus(void)
{
  if (focus_change_active) return core.focus;
  if (core.focus && !OBJ_IsHidden(core.focus)) {
    return core.focus;
  }
  if (core.focus) _ClearHiddenFocus();
  return NULL;
}

bool_t OBJ_IsFocused(struct Object const *pobj) {
  if (core.focus && !focus_change_active && OBJ_IsHidden(core.focus)) _ClearHiddenFocus();
  return core.focus == pobj;
}

void OBJ_SetHover(struct Object *pobj) {
  core.hover2 = pobj;
}

struct Object *core_GetHover(void) {
  return core.hover;
}

bool_t
OBJ_AttachPropertyProgram(struct Object *self,
                          lpcString_t name,
                          lpcString_t program,
                          eBindingMode_t mode,
                          bool_t enabled)
{
  struct Property *property = strchr(name, '.') ? OBJ_FindLongProperty(self, fnv1a32(name))
                                               : OBJ_FindShortProperty(self, fnv1a32(name));
  return property && PROP_SetBinding(property, program, mode, enabled);
}
