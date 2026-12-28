#include <ctype.h>
#include <source/core/core_local.h>
#include <filesystem/filesystem.h>

#include <source/core/property/property_internal.h>

extern int parse_property(const char* str,
                          struct PropertyType const* prop,
                          void* valueptr);

static struct Object *
_TriggerSender(struct Object *hObject, struct Trigger_TriggeredEventArgs const* triggered)
{
  return (triggered && triggered->Sender) ? triggered->Sender : hObject;
}

static struct Object *
_ActionSender(struct Object *hObject, struct Action_DispatchEventArgs const* dispatch)
{
  return (dispatch && dispatch->Sender) ? dispatch->Sender : hObject;
}

static bool_t
_SetTargetVisible(struct Object *target, bool_t visible)
{
  if (!target) return FALSE;
  struct Property* vis = OBJ_FindLongProperty(target, ID_Node_Visible);
  if (vis) {
    PROP_SetValue(vis, &visible);
    return TRUE;
  } else {
    return FALSE;
  }
}

static lpcString_t
_BindingSkipSpace(lpcString_t s)
{
  while (s && *s && isspace((unsigned char)*s)) s++;
  return s;
}


static lpcString_t
_BindingGetStringProperty(struct Object *obj, uint32_t ident)
{
  struct Property *prop = OBJ_FindLongProperty(obj, ident);
  if (!prop) {
    return NULL;
  }
  if (PROP_GetType(prop) != kDataTypeString) {
    return NULL;
  }
  return *(lpcString_t*)PROP_GetValue(prop);
}

static int
_BindingGetIntProperty(struct Object *obj, uint32_t ident, int fallback)
{
  struct Property *prop = OBJ_FindLongProperty(obj, ident);
  if (!prop) {
    return fallback;
  }
  if (PROP_GetType(prop) != kDataTypeEnum &&
      PROP_GetType(prop) != kDataTypeInt &&
      PROP_GetType(prop) != kDataTypeBool) {
    return fallback;
  }
  return *(int*)PROP_GetValue(prop);
}


static LRESULT
_BindingCompileToProperty(struct Object *hObject,
                         struct Binding *binding,
                         struct Property *property,
                         bool_t normalize_markup)
{
  if (!property) {
    Con_Error("Binding.Compile requires a target property in lParam");
    return TRUE;
  }

  lpcString_t expr = _BindingGetStringProperty(hObject, ID_Binding_Expression);
  if (!expr || !*expr) {
    expr = OBJ_GetTextContent(hObject);
  }
  expr = _BindingSkipSpace(expr);
  if (!expr || !*expr) {
    Con_Error("Binding has no expression for property '%s'", PROP_GetName(property));
    return TRUE;
  }

  enum BindingMode mode = _BindingGetIntProperty(hObject, ID_Binding_Mode, kBindingModeExpression);
  bool_t enabled = _BindingGetIntProperty(hObject, ID_Binding_Enabled, TRUE) ? TRUE : FALSE;

  lpcString_t final_expr = expr;
  fixedString_t normalized_expr = {0};
  if (normalize_markup) {
    size_t len = strlen(expr);
    if (len > 9 && !strncmp(expr, "{Binding ", 9) && expr[len - 1] == '}') {
      /* {Binding X} -> {X}; runtime default resolves X from the bound object first. */
      snprintf(normalized_expr, sizeof(normalized_expr), "{%.*s}", (int)(len - 10), expr + 9);
      final_expr = normalized_expr;
    } else if (*expr != '{') {
      /* Bare path X → {X}; runtime default resolves relative to template root */
      snprintf(normalized_expr, sizeof(normalized_expr), "{%s}", expr);
      final_expr = normalized_expr;
    }
  }

  binding->property = property;
  if (!PROP_SetBinding(property, final_expr, mode, enabled)) {
    Con_Error("Binding failed for property '%s' on '%s'",
              PROP_GetName(property),
              OBJ_GetClassName(PROP_GetObject(property)));
  }

  return TRUE;
}

static void
_TriggerUnwatch(struct Trigger *trigger)
{
  if (!trigger->_watched) return;
  struct Trigger **slot = &trigger->_watched->watchers;
  while (*slot && *slot != trigger) slot = &(*slot)->_next;
  if (*slot) *slot = trigger->_next;
  trigger->_watched = NULL;
  trigger->_next = NULL;
}

void
Trigger_ForgetProperty(struct Property *property)
{
  while (property->watchers) _TriggerUnwatch(property->watchers);
}

static void
_TriggerWatch(struct Object *object, struct Trigger *trigger)
{
  struct OnPropertyChangedTrigger *change = GetOnPropertyChangedTrigger(object);
  lpcString_t name = change ? change->Property : trigger->Property;
  struct Object *source = trigger->_host;
  if (source && change && change->SourceNode && *change->SourceNode)
    source = OBJ_FindByPath(source, change->SourceNode);
  struct Property *property = source && name && *name ? OBJ_FindPropertyByPath(source, name) : NULL;
  if (property == trigger->_watched) {
    if (change && change->_initialValuePending && property) {
      change->_initialValuePending = FALSE;
      _SendMessage(object, Trigger, Triggered, .Sender = trigger->_host);
    }
    return;
  }
  _TriggerUnwatch(trigger);
  if (!property) return;
  trigger->_watched = property;
  struct Trigger **slot = &property->watchers;
  while (*slot) slot = &(*slot)->_next;
  *slot = trigger;
  if (change && change->_initialValuePending) {
    change->_initialValuePending = FALSE;
    _SendMessage(object, Trigger, Triggered, .Sender = trigger->_host);
  }
}

static bool_t
_TriggerMatchesValue(struct Trigger *trigger, struct Property *property)
{
  void const *value = PROP_GetValue(property);
  if (!value) return FALSE;
  switch (PROP_GetType(property)) {
    case kDataTypeFloat: return fabsf(*(float const *)value - trigger->Value) < 0.001f;
    case kDataTypeInt:
    case kDataTypeBool:
    case kDataTypeEnum: return *(int const *)value == trigger->Value;
    default: return FALSE;
  }
}

void
Trigger_NotifyProperty(struct Property *property, bool_t identical)
{
  // An action may replace the whole trigger list, including later observers.
  size_t count = 0;
  for (struct Trigger *t = property->watchers; t; t = t->_next) count++;
  struct Object *local[8], **items = count <= 8 ? local : malloc(count * sizeof(*items));
  if (!items) return;
  size_t n = 0;
  for (struct Trigger *t = property->watchers; t; t = t->_next) {
    items[n] = CMP_GetObject(t);
    OBJ_AddRef(items[n++]);
  }
  for (size_t i = 0; i < n; i++) {
    struct Trigger *t = GetTrigger(items[i]);
    if (t && t->_active && GetOnPropertyChangedTrigger(items[i])) _TriggerWatch(items[i], t);
    struct OnPropertyChangedTrigger *change = GetOnPropertyChangedTrigger(items[i]);
    if (t && t->_watched == property &&
        ((change && (!identical || !change->IgnoreIdenticalValue)) ||
         (!identical && _TriggerMatchesValue(t, property))))
      _SendMessage(items[i], Trigger, Triggered, .Sender = t->_host);
    OBJ_ReleaseRef(items[i]);
  }
  if (items != local) free(items);
}

static void
_TriggerUpdateData(struct Object *object, struct Trigger *trigger)
{
  struct DataTrigger *data = GetDataTrigger(object);
  if (!data) return;
  struct Property *condition = OBJ_FindLongProperty(object, ID_Trigger_Condition);
  bool_t apply = trigger->_active && (data->_forced ||
                 (trigger->Condition && !PROP_IsNull(condition) &&
                 (!condition->binding || condition->bindingEvaluated)));
  if (data->_applied == apply) return;
  data->_applied = apply;
  if (apply) {
    _SendMessage(object, Trigger, Triggered, .Sender = trigger->_host);
  } else {
    FOR_EACH_OBJECT(child, object)
      _SendMessage(child, Action, Revert, .Sender = trigger->_host);
  }
}

static void
_TriggerActivate(struct Object *object, struct Trigger *trigger, bool_t active)
{
  if (trigger->_active == active) return;
  trigger->_active = active;
  if (active) {
    struct OnPropertyChangedTrigger *change = GetOnPropertyChangedTrigger(object);
    if (change) change->_initialValuePending = !change->IgnoreInitialValue;
    struct MessageTrigger *message = GetMessageTrigger(object);
    struct EventTrigger *event = GetEventTrigger(object);
    lpcString_t name = event && event->RoutedEvent ? event->RoutedEvent : message ? message->Message : NULL;
    if (name && (!strcmp(name, "Node.MouseEnter") || !strcmp(name, "Node.MouseLeave")))
      OBJ_SetFlags(trigger->_host, OBJ_GetFlags(trigger->_host) | OF_HOVERABLE);
    _TriggerWatch(object, trigger);
    _SendMessage(object, Object, Attached, .Sender = trigger->_host);
  } else {
    struct OnPropertyChangedTrigger *change = GetOnPropertyChangedTrigger(object);
    if (change) change->_initialValuePending = FALSE;
    _TriggerUnwatch(trigger);
    OBJ_SendMessageW(object, ID_Object_Detached, 0, NULL);
  }
  _TriggerUpdateData(object, trigger);
}

struct TriggerList
Trigger_GetList(struct Object *host)
{
  struct TriggerList list = {0};
  if (!(OBJ_GetFlags(host) & OF_HAS_TRIGGERS)) return list;
  struct Node *node = GetNode(host);
  if (node) return (struct TriggerList){ (struct Object **)node->Triggers, node->NumTriggers };
  // Screen and Popup store Node.Triggers as an attached property.
  for (struct Property *p = OBJ_GetProperties(host); p; p = p->next) {
    if (PROP_GetLongIdentifier(p) != ID_Node_Triggers) continue;
    void const *slot = PROP_GetRawValueSlot(p);
    if (slot) memcpy(&list, slot, sizeof(list.items) + sizeof(list.count));
    break;
  }
  return list;
}

void
Trigger_SetHost(struct Object *host, bool_t attached)
{
  struct TriggerList list = Trigger_GetList(host);
  FOR_LOOP(i, list.count) {
    struct Object *object = list.items[i];
    struct Trigger *trigger = GetTrigger(object);
    if (!trigger) continue;
    if (trigger->_host && trigger->_host != host) {
      if (attached) Con_Error("A trigger cannot be attached to two nodes");
      continue;
    }
    if (attached && !trigger->_host) {
      trigger->_host = host;
      trigger->_attachPending = TRUE;
      if (GetOnAttachedTrigger(object)) {
        PROP_Update(Trigger_GetProperty(object, kTriggerCondition));
        PROP_Update(Trigger_GetProperty(object, kTriggerEnabled));
      }
    }
    _TriggerActivate(object, trigger, attached && trigger->Enabled);
    if (!attached) {
      trigger->_host = NULL;
      trigger->_attachPending = FALSE;
    }
  }
}

void
Trigger_SetSubtree(struct Object *host, bool_t attached)
{
  Trigger_SetHost(host, attached);
  FOR_EACH_OBJECT(child, host) Trigger_SetSubtree(child, attached);
}

void
Trigger_RefreshSources(struct Object *host)
{
  struct TriggerList list = Trigger_GetList(host);
  FOR_LOOP(i, list.count) {
    struct Object *object = list.items[i];
    struct Trigger *t = GetTrigger(object);
    if (t && t->_active && GetOnPropertyChangedTrigger(object)) _TriggerWatch(object, t);
  }
}

void
Trigger_UpdateBindings(struct Object *host)
{
  struct TriggerList list = Trigger_GetList(host);
  FOR_LOOP(i, list.count) {
    struct Object *object = list.items[i];
    struct Trigger *trigger = GetTrigger(object);
    if (!trigger || trigger->_host != host) continue;
    for (struct Property *p = OBJ_GetProperties(object); p; p = p->next)
      if (p->binding) PROP_Update(p);
    if (trigger->_active && GetOnPropertyChangedTrigger(object)) _TriggerWatch(object, trigger);
    _TriggerUpdateData(object, trigger);
  }
}

HANDLER(Trigger, Object, Attached)
{
  if (!pTrigger->_host && pTrigger->Property) {
    struct Property *prop = OBJ_FindPropertyByPath(hObject, pTrigger->Property);
    if (prop) PROP_SetFlag(prop, PF_USED_IN_TRIGGER);
  }
  return FALSE;
}

HANDLER(Binding, Binding, Compile)
{
  return _BindingCompileToProperty(hObject,
                                   pBinding,
                                   (struct Property *)pCompile,
                                   TRUE);
}

HANDLER(BindingExpression, Binding, Compile)
{
  return _BindingCompileToProperty(hObject,
                                   (struct Binding *)pBindingExpression,
                                   (struct Property *)pCompile,
                                   FALSE);
}

HANDLER(Trigger, Object, PropertyChanged)
{
  if (!pPropertyChanged || !pPropertyChanged->Property) return FALSE;
  struct Property *p = pPropertyChanged->Property;
  if (pTrigger->_host) {
    switch (PROP_GetLongIdentifier(p)) {
      case ID_Trigger_Enabled:
        _TriggerActivate(hObject, pTrigger, pTrigger->Enabled);
        break;
      case ID_Trigger_Condition:
        _TriggerUpdateData(hObject, pTrigger);
        break;
      case ID_OnTimerTrigger_Interval:
        if (pTrigger->_active) {
          _TriggerActivate(hObject, pTrigger, FALSE);
          _TriggerActivate(hObject, pTrigger, TRUE);
        }
        break;
      case ID_Trigger_Property:
      case ID_OnPropertyChangedTrigger_Property:
      case ID_OnPropertyChangedTrigger_SourceNode:
        if (pTrigger->_active) _TriggerWatch(hObject, pTrigger);
        break;
    }
  } else if (pTrigger->Property && OBJ_FindPropertyByPath(hObject, pTrigger->Property) == p &&
             _TriggerMatchesValue(pTrigger, p)) {
    _SendMessage(hObject, Trigger, Triggered, .Sender = hObject);
  }
  return FALSE;
}

HANDLER(OnAttachedTrigger, Object, Attached)
{
  struct Trigger *trigger = GetTrigger(hObject);
  if (!trigger || !trigger->_attachPending) return FALSE;
  trigger->_attachPending = FALSE;
  struct Object *sender = trigger->_host;
  if (!sender) sender = OBJ_GetParent(hObject);
  _SendMessage(hObject, Trigger, Triggered, .Sender = sender ? sender : hObject);
  return FALSE;
}

HANDLER(Trigger, Trigger, Triggered)
{
  struct DataTrigger *data = GetDataTrigger(hObject);
  if (!pTrigger->Enabled || (!pTrigger->Condition && !(data && data->_forced)) || pTrigger->_firing)
    return FALSE;
  struct Object *sender = _TriggerSender(hObject, pTriggered);
  pTrigger->_firing = TRUE;
  LRESULT handled = FALSE;
  FOR_EACH_OBJECT(child, hObject) {
    LRESULT result = _SendMessage(child, Action, Dispatch, .Sender = sender);
    if (result) handled = result;
  }
  pTrigger->_firing = FALSE;
  return handled;
}

HANDLER(DataTrigger, DataTrigger, ForceApplyActions)
{
  pDataTrigger->_forced = TRUE;
  _TriggerUpdateData(hObject, GetTrigger(hObject));
  return FALSE;
}

HANDLER(DataTrigger, DataTrigger, RevokeForceApplyActions)
{
  pDataTrigger->_forced = FALSE;
  _TriggerUpdateData(hObject, GetTrigger(hObject));
  return FALSE;
}

HANDLER(Setter, Action, Dispatch)
{
  if (!pSetter->Property || !pSetter->Value)
    return Con_Error("Setter missing Property or Value"), FALSE;

  struct Object *sender = _ActionSender(hObject, pDispatch);
  struct Object *target = pSetter->Target ? OBJ_FindByPath(sender, pSetter->Target) : sender;
  if (!target) return Con_Error("Setter could not resolve target %s", pSetter->Target), FALSE;
  struct ApplyPropertyAction *apply = GetApplyPropertyAction(hObject);
  struct Property *p = OBJ_FindPropertyByPath(target, pSetter->Property);
  if (!p) {
    if (!apply && OBJ_SetShorthandValueFromString(target, pSetter->Property, pSetter->Value))
      return FALSE;
    return Con_Error("Setter could not find property %s on %s",
                     pSetter->Property, OBJ_GetClassName(target)), FALSE;
  }
  if (PROP_GetDesc(p)->IsArray || PROP_GetDesc(p)->IsReadOnly ||
      PROP_GetType(p) == kDataTypeEvent || PROP_GetSize(p) > MAX_PROPERTY_STRING)
    return Con_Error("Unsupported setter property %s", pSetter->Property), FALSE;

  _Alignas(max_align_t) char buf[MAX_PROPERTY_STRING] = {0};
  if (!parse_property(pSetter->Value, PROP_GetDesc(p), buf))
    return Con_Error("Setter could not parse value '%s' for property %s",
                     pSetter->Value, pSetter->Property), FALSE;

  if (!apply) PROP_SetValue(p, buf);
  else if (!GetDataTrigger(OBJ_GetParent(hObject)))
    Con_Error("ApplyPropertyAction requires a DataTrigger");
  else if (PROP_BeginStateOverride(p, apply)) {
    if (apply->_property && apply->_property != p) PROP_EndStateOverride(apply->_property, apply);
    apply->_property = p;
    PROP_FindStateOverride(p, apply)->weakSlot = &apply->_property;
    PROP_SetStateOverride(p, apply, buf);
  }
  if (PROP_GetType(p) == kDataTypeString) free(*(char **)buf);
  return FALSE;
}

static void
_ApplyPropertyRevert(struct ApplyPropertyAction *action)
{
  if (action->_property) PROP_EndStateOverride(action->_property, action);
}

HANDLER(ApplyPropertyAction, Action, Revert)
{
  _ApplyPropertyRevert(pApplyPropertyAction);
  return FALSE;
}

HANDLER(ApplyPropertyAction, Object, Detached)
{
  _ApplyPropertyRevert(pApplyPropertyAction);
  return FALSE;
}

HANDLER(HideAction, Action, Dispatch)
{
  if (!pHideAction->Path || !*pHideAction->Path) {
    Con_Error("HideAction missing Path");
    return FALSE;
  }

  struct Object *sender = _ActionSender(hObject, pDispatch);
  struct Object *target = OBJ_FindByPath(sender, pHideAction->Path);
  if (!target) {
    Con_Error("HideAction could not resolve path '%s'", pHideAction->Path);
    return FALSE;
  }

  _SetTargetVisible(target, FALSE);
  return TRUE;
}

HANDLER(HideAction, Object, Attached)
{
  return FALSE;
}

static void
_OnTimerTriggerStop(struct Object *hObject, struct OnTimerTrigger *pOnTimerTrigger)
{
  if (pOnTimerTrigger->_timerId > 0) {
    OBJ_CancelTimer(hObject, pOnTimerTrigger->_timerId);
    pOnTimerTrigger->_timerId = 0;
  }
}

HANDLER(OnTimerTrigger, Object, Attached)
{
  struct Trigger *trigger = GetTrigger(hObject);
  if (!trigger || !trigger->Enabled || pOnTimerTrigger->_timerId > 0)
    return FALSE;
  int interval = pOnTimerTrigger->Interval;
  pOnTimerTrigger->_timerId = OBJ_SetTimer(hObject, interval > 0 ? interval : 1);
  return FALSE;
}

HANDLER(OnTimerTrigger, Object, Detached)
{
  _OnTimerTriggerStop(hObject, pOnTimerTrigger);
  return FALSE;
}

HANDLER(OnTimerTrigger, Object, Destroy)
{
  _OnTimerTriggerStop(hObject, pOnTimerTrigger);
  return FALSE;
}

HANDLER(OnTimerTrigger, Object, Timer)
{
  struct Trigger *trigger = GetTrigger(hObject);
  if (!trigger || !trigger->Enabled || !pTimer || pTimer->timerId != pOnTimerTrigger->_timerId)
    return FALSE;
  struct Object *sender = trigger->_host ? trigger->_host : OBJ_GetParent(hObject);
  _SendMessage(hObject, Trigger, Triggered,
               .Sender = sender ? sender : hObject);
  return FALSE;
}
