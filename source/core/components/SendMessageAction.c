#include <source/core/core_local.h>
#include <source/core/object/object_internal.h>

static struct Object *
_SendMessageActionSender(struct Object *hObject,
                         struct Action_DispatchEventArgs const* dispatch)
{
  return (dispatch && dispatch->Sender) ? dispatch->Sender : hObject;
}

static bool_t
_ClassInherits(struct ClassDesc const *cls, uint32_t parent)
{
  if (!cls) return FALSE;
  if (!parent || cls->ClassID == parent) return TRUE;
  for (uint32_t const *id = cls->ParentClasses; *id; id++) {
    if (_ClassInherits(OBJ_FindClassW(*id), parent)) {
      return TRUE;
    }
  }
  return FALSE;
}

static struct component *
_FindMessageActionPayload(struct Object *action)
{
  FOR_EACH_LIST(struct component, cmp, action ? action->components : NULL) {
    if (cmp->pcls->ClassID == ID_SendMessageAction) {
      continue;
    }
    if (_ClassInherits(cmp->pcls, ID_SendMessageAction)) {
      return cmp;
    }
  }
  return NULL;
}

struct action_context_scope {
  struct Property *property;
  struct Object *original;
  uint32_t flags;
  bool_t changed;
};

static struct action_context_scope
_InheritDataContext(struct Object *action, struct Object *sender)
{
  struct action_context_scope scope = {0};
  struct Property *prop = OBJ_FindShortProperty(action, fnv1a32("DataContext"));
  struct Node *node = GetNode(sender);
  if (!prop || PROP_GetType(prop) != kDataTypeObject || !node || !node->DataContext ||
      (prop->flags & PF_MODIFIED)) return scope;
  void *current = NULL;
  memcpy(&current, PROP_GetValue(prop), sizeof(current));
  if (current) return scope;
  struct Object *data = CMP_GetObject(node->DataContext);
  scope.property = prop;
  scope.original = current;
  scope.flags = prop->flags;
  scope.changed = TRUE;
  PROP_SetValue(prop, &data);
  return scope;
}

static LRESULT
_DispatchSynchronousMessage(void *context, struct Object *current, struct Object *target,
                            uint32_t message, wParam_t wparam, lParam_t payload)
{
  (void)context;
  if (current == target) return OBJ_SendMessageW(target, message, wparam, payload);
  return OBJ_SendMessageFrom(current, target, message, wparam, payload);
}

ORCA_API LRESULT
core_RouteObjectMessage(struct Object *target, enum MessageRouting route,
                        uint32_t message, wParam_t wparam, lParam_t payload,
                        core_route_dispatch_fn dispatch, void *context)
{
  if (!target || !dispatch) return FALSE;
  if (route == kMessageRoutingDirect)
    return dispatch(context, target, target, message, wparam, payload);
  // Actions may move nodes. Keep both phases on the original route.
  size_t depth = 0;
  for (struct Object *o = target; o; o = OBJ_GetParent(o)) depth++;
  struct Object *local[16], **path = depth <= 16 ? local : malloc(depth * sizeof(*path));
  if (!path) return FALSE;
  size_t n = 0;
  for (struct Object *o = target; o; o = OBJ_GetParent(o)) {
    OBJ_AddRef(o);
    path[n++] = o;
  }
  LRESULT result = FALSE;
  if (route != kMessageRoutingBubbling)
    for (size_t i = depth; i > 1 && !result; i--)
      result = dispatch(context, path[i - 1], target, message, wparam, payload);
  size_t end = route == kMessageRoutingTunneling ? 1 : depth;
  for (size_t i = 0; i < end && !result; i++)
    result = dispatch(context, path[i], target, message, wparam, payload);
  for (size_t i = 0; i < depth; i++) OBJ_ReleaseRef(path[i]);
  if (path != local) free(path);
  return result;
}

HANDLER(SendMessageAction, Action, Dispatch)
{
  struct component *payload_cmp = _FindMessageActionPayload(hObject);
  if (!payload_cmp) {
    Con_Error("SendMessageAction could not find a generated message payload");
    return FALSE;
  }

  struct Object *sender = _SendMessageActionSender(hObject, pDispatch);
  struct Object *target = sender;
  bool_t explicit_target = FALSE;
  if (pSendMessageAction->Target && *pSendMessageAction->Target) {
    explicit_target = TRUE;
    target = OBJ_FindByPath(sender, pSendMessageAction->Target);
    if (!target) {
      Con_Error("%s could not resolve target path '%s'",
                payload_cmp->pcls->ClassName,
                pSendMessageAction->Target);
      return FALSE;
    }
  }
  struct action_context_scope contextScope = _InheritDataContext(hObject, sender);

  uint32_t message = payload_cmp->pcls->ClassID;
  bool_t has_payload = payload_cmp->pcls->NumProperties > 0;
  lParam_t payload = has_payload ? payload_cmp->pUserData : NULL;

  if (pSendMessageAction->Mode == kDispatchModePost) {
    struct Property *routingProperty = SendMessageAction_GetProperty(hObject, kSendMessageActionRouting);
    if (!PROP_IsNull(routingProperty))
      axPostMessageRoutedDataW(target, message, 0, payload,
                               has_payload ? payload_cmp->pcls->ClassSize : 0,
                               pSendMessageAction->Routing);
    else if (has_payload)
      axPostMessageDataW(target, message, 0, payload, payload_cmp->pcls->ClassSize);
    else
      axPostMessageW(target, message, 0, NULL);
    if (contextScope.changed) {
      PROP_SetValue(contextScope.property, &contextScope.original);
      contextScope.property->flags = contextScope.flags;
    }
    return TRUE;
  }

  enum MessageRouting route = pSendMessageAction->Routing;
  if (PROP_IsNull(SendMessageAction_GetProperty(hObject, kSendMessageActionRouting)))
    route = explicit_target ? kMessageRoutingDirect : kMessageRoutingBubbling;
  LRESULT result = core_RouteObjectMessage(target, route, message, 0, payload,
                                            _DispatchSynchronousMessage, NULL);
  if (contextScope.changed) {
    PROP_SetValue(contextScope.property, &contextScope.original);
    contextScope.property->flags = contextScope.flags;
  }
  return result;
}
