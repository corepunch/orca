#include "object_internal.h"
#include <source/core/animation.h>
#include <errno.h>
#include <limits.h>
#include <strings.h>

extern int parse_property(const char* str,
                          struct PropertyType const* prop,
                          void* valueptr);
extern void read_property(lua_State *L,
                          int idx,
                          struct PropertyType const* prop,
                          void* valueptr);
extern int luaX_readProperty(lua_State* L, int idx, struct Property *p);
extern int write_property(lua_State *L,
                          struct PropertyType const* prop,
                          void const* valueptr);

struct AnimationDispatch {
  struct AnimationDispatch *previous;
  struct component **components;
  size_t count;
};

static struct AnimationDispatch *animation_dispatch;

static void
AnimationDispatch_Forget(struct component *component)
{
  // Invalidate before freeing: a replacement can reuse the same address.
  for (struct AnimationDispatch *dispatch = animation_dispatch; dispatch; dispatch = dispatch->previous)
    for (size_t i = 0; i < dispatch->count; i++)
      if (dispatch->components[i] == component) dispatch->components[i] = NULL;
}

static LRESULT
OBJ_AnimateComponents(struct Object *object, wParam_t wParam, lParam_t lParam)
{
  struct component *local[16], **components = local;
  size_t count = 0;
  FOR_EACH_LIST(struct component, component, object->components) count++;
  if (count > sizeof(local) / sizeof(*local)) {
    components = malloc(count * sizeof(*components));
    if (!components) return FALSE;
  }
  size_t i = 0;
  FOR_EACH_LIST(struct component, component, object->components) components[i++] = component;
  struct AnimationDispatch dispatch = { animation_dispatch, components, count };
  animation_dispatch = &dispatch;
  OBJ_AddRef(object);
  ANIM_BeginFrame();
  LRESULT handled = FALSE;
  for (i = 0; i < count; i++) {
    struct component *component = components[i];
    if (component && component->pcls->ObjProc &&
        component->pcls->ObjProc(object, component->pUserData, ID_Object_Animate, wParam, lParam))
      handled = TRUE;
  }
  ANIM_EndFrame();
  animation_dispatch = dispatch.previous;
  if (components != local) free(components);
  OBJ_ReleaseRef(object);
  return handled;
}

struct component*
OBJ_AddComponent(struct Object *pobj, uint32_t class_id)
{
  PROP_InvalidateBindingPaths();
  struct ClassDesc const *cls = OBJ_FindClassW(class_id);
  if (!cls) {
    Con_Error("Class ID 0x%08x not found\n", class_id);
    return NULL;
  }
  size_t clsSize = sizeof(struct component) + CMP_PropertyOffset(cls->ClassSize);
  size_t propsSize = cls->NumProperties * sizeof(void*);
  struct component* comp = ZeroAlloc(clsSize + propsSize);

  assert(comp);

  if (cls->Defaults) {
    memcpy(comp->pUserData, cls->Defaults, cls->ClassSize);
  }

  comp->pcls = cls;
  comp->pobj = pobj;
  
  ADD_TO_LIST_END(struct component, comp, pobj->components);
  if (class_id == ID_MessageTrigger) pobj->flags |= OF_HAS_TRIGGERS;
  if (class_id == ID_StyleController && !pobj->style_component) pobj->style_component = comp;

  for (uint32_t const* p = cls->ParentClasses; *p; OBJ_AddComponent(pobj, *(p++)));

  return comp;
}

struct Object *
CMP_GetOwner(struct component* hcmp)
{
  return hcmp->pobj;
}

struct Property *
_CreateClassProperty(struct Object *object, uint32_t ident)
{
  FOR_EACH_LIST(struct component, cmp, object->components)
  {
    FOR_LOOP(i, cmp->pcls->NumProperties)
    {
      struct PropertyType const *pdesc = &cmp->pcls->Properties[i];
      if (pdesc->ShortIdentifier == ident ||
          pdesc->FullIdentifier == ident)
      {
        return OBJ_AddComponentProperty(NULL, cmp, pdesc);
      }
    }
  }
  return NULL;
}

struct PropertyType const *
OBJ_FindImplicitPropertyType(struct Object *object, lpcString_t name)
{
  uint32_t identifier = fnv1a32(name);
  FOR_EACH_LIST(struct component, cmp, object->components) {
    FOR_LOOP(i, cmp->pcls->NumProperties) {
      struct PropertyType const *pdesc = &cmp->pcls->Properties[i];
      if (pdesc->ShortIdentifier == identifier) {
        return (struct PropertyType const *)pdesc;
      }
    }
  }
  return NULL;
}

struct PropertyType const *
OBJ_FindExplicitPropertyType(struct Object *object, lpcString_t name)
{
  uint32_t identifier = fnv1a32(name);
  FOR_EACH_LIST(struct component, cmp, object->components) {
    FOR_LOOP(i, cmp->pcls->NumProperties) {
      struct PropertyType const *pdesc = &cmp->pcls->Properties[i];
      if (pdesc->FullIdentifier == identifier) {
        return (struct PropertyType const *)pdesc;
      }
    }
  }
  return core_FindPropertyType(identifier);
}

struct PropertyShorthand const *
OBJ_FindImplicitShorthand(struct Object *object, lpcString_t name)
{
  uint32_t identifier = fnv1a32(name);
  FOR_EACH_LIST(struct component, cmp, object->components) {
    FOR_LOOP(i, cmp->pcls->NumShorthands) {
      struct PropertyShorthand const *sh = &cmp->pcls->Shorthands[i];
      if (sh->ShortIdentifier == identifier) {
        return sh;
      }
    }
  }
  return NULL;
}

struct PropertyShorthand const *
OBJ_FindExplicitShorthand(struct Object *object, lpcString_t name)
{
  uint32_t identifier = fnv1a32(name);
  FOR_EACH_LIST(struct component, cmp, object->components) {
    FOR_LOOP(i, cmp->pcls->NumShorthands) {
      struct PropertyShorthand const *sh = &cmp->pcls->Shorthands[i];
      if (sh->FullIdentifier == identifier) {
        return sh;
      }
    }
  }
  return OBJ_FindPropertyShorthand(identifier);
}

static struct PropertyShorthand const *
find_shorthand(struct Object *object, lpcString_t name)
{
  struct PropertyShorthand const *sh = OBJ_FindImplicitShorthand(object, name);
  return sh ? sh : OBJ_FindExplicitShorthand(object, name);
}

static bool_t
apply_shorthand_struct(struct Object *object,
                       struct PropertyShorthand const *sh,
                       void *value,
                       uint64_t present_mask,
                       bool_t has_present_mask)
{
  bool_t ok = TRUE;
  FOR_LOOP(i, sh->NumTargets) {
    struct PropertyShorthandTarget const *target = &sh->Targets[i];
    if (has_present_mask && target->PresentBit &&
        !(present_mask & target->PresentBit)) {
      continue;
    }
    void *src = (char *)value + target->Offset;
    struct Property *property = OBJ_FindLongProperty(object, target->PropertyID);
    if (!property) {
      ok = FALSE;
      continue;
    }
    PROP_SetValue(property, src);
    if (PROP_GetType(property) == kDataTypeString) {
      free(*(char **)src);
      *(char **)src = NULL;
    }
  }
  return ok;
}

bool_t
OBJ_SetShorthandValueFromString(struct Object *object,
                                lpcString_t name,
                                lpcString_t value)
{
  struct PropertyShorthand const *sh = find_shorthand(object, name);
  if (!sh || !value) {
    return FALSE;
  }

  struct PropertyType fake = {
    .Name = sh->Name,
    .Category = sh->Category,
    .ShortIdentifier = sh->ShortIdentifier,
    .FullIdentifier = sh->FullIdentifier,
    .Offset = 0,
    .DataSize = sh->StructSize,
    .DataType = kDataTypeStruct,
    .TypeString = sh->TypeString,
  };
  void *tmp = calloc(1, sh->StructSize);
  if (!tmp) {
    return FALSE;
  }
  bool_t parsed = parse_property(value, &fake, tmp);
  bool_t has_present_mask = FALSE;
  uint64_t present_mask = parsed ? OBJ_GetStructParseMask(&has_present_mask) : 0;
  bool_t ok = parsed &&
              apply_shorthand_struct(object, sh, tmp,
                                     present_mask, has_present_mask);
  free(tmp);
  return ok;
}

bool_t
OBJ_SetShorthandValueFromStruct(struct Object *object,
                                lpcString_t name,
                                void *value)
{
  struct PropertyShorthand const *sh = find_shorthand(object, name);
  if (!sh || !value) {
    return FALSE;
  }
  return apply_shorthand_struct(object, sh, value, 0, FALSE);
}

bool_t
OBJ_SetShorthandValueFromLua(lua_State *L,
                             struct Object *object,
                             lpcString_t name,
                             int value_idx)
{
  struct PropertyShorthand const *sh = find_shorthand(object, name);
  if (!sh) {
    return FALSE;
  }

  value_idx = lua_absindex(L, value_idx);
  if (lua_istable(L, value_idx)) {
    bool_t ok = TRUE;
    FOR_LOOP(i, sh->NumTargets) {
      struct PropertyShorthandTarget const *target = &sh->Targets[i];
      struct Property *property = OBJ_FindLongProperty(object, target->PropertyID);
      if (!property) {
        ok = FALSE;
        continue;
      }
      lua_getfield(L, value_idx, target->Name);
      if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_getfield(L, value_idx, PROP_GetName(property));
      }
      if (!lua_isnil(L, -1)) {
        luaX_readProperty(L, -1, property);
      }
      lua_pop(L, 1);
    }
    return ok;
  }
  if (lua_isstring(L, value_idx)) {
    return OBJ_SetShorthandValueFromString(object, name, lua_tostring(L, value_idx));
  }

  struct PropertyType fake = {
    .Name = sh->Name,
    .Category = sh->Category,
    .ShortIdentifier = sh->ShortIdentifier,
    .FullIdentifier = sh->FullIdentifier,
    .Offset = 0,
    .DataSize = sh->StructSize,
    .DataType = kDataTypeStruct,
    .TypeString = sh->TypeString,
  };
  void *tmp = calloc(1, sh->StructSize);
  if (!tmp) {
    return FALSE;
  }
  read_property(L, value_idx, &fake, tmp);
  bool_t ok = apply_shorthand_struct(object, sh, tmp, 0, FALSE);
  free(tmp);
  return ok;
}

bool_t
OBJ_PushShorthandValue(lua_State *L,
                       struct Object *object,
                       lpcString_t name)
{
  struct PropertyShorthand const *sh = find_shorthand(object, name);
  if (!sh) {
    return FALSE;
  }
  void *tmp = calloc(1, sh->StructSize);
  if (!tmp) {
    lua_pushnil(L);
    return TRUE;
  }
  FOR_LOOP(i, sh->NumTargets) {
    struct PropertyShorthandTarget const *target = &sh->Targets[i];
    struct Property *property = OBJ_FindLongProperty(object, target->PropertyID);
    if (property && !PROP_IsNull(property)) {
      memcpy((char *)tmp + target->Offset, PROP_GetValue(property), PROP_GetSize(property));
    }
  }
  struct PropertyType fake = {
    .Name = sh->Name,
    .Category = sh->Category,
    .ShortIdentifier = sh->ShortIdentifier,
    .FullIdentifier = sh->FullIdentifier,
    .Offset = 0,
    .DataSize = sh->StructSize,
    .DataType = kDataTypeStruct,
    .TypeString = sh->TypeString,
  };
  write_property(L, &fake, tmp);
  free(tmp);
  return TRUE;
}

void
OBJ_EnumClassProperties(struct Object *object,
                        void (*fnProc)(struct Object const *,
                                       struct PropertyType const *,
                                       struct ClassDesc const *cdesc,
                                       void const*,
                                       void*),
                        void* parm)
{
  FOR_EACH_LIST(struct component, cmp, object->components) {
    FOR_LOOP(i, cmp->pcls->NumProperties) {
      struct PropertyType const *pdesc = &cmp->pcls->Properties[i];
      fnProc(object, pdesc, cmp->pcls, cmp->pUserData+pdesc->Offset, parm);
    }
  }
}

bool_t
CMP_SetProperty(struct component* comp, struct Property *property)
{
  FOR_LOOP(index, comp->pcls->NumProperties)
  {
    struct PropertyType const *pdesc = comp->pcls->Properties + index;
    if (PROP_GetLongIdentifier(property) == pdesc->FullIdentifier) {
      struct Property ** properties = (void*)(comp->pUserData + CMP_PropertyOffset(comp->pcls->ClassSize));
      // Component defaults are shallow copies. Once a property owns its
      // storage, writes and PROP_Clear must be able to free the string.
      if (pdesc->DataType == kDataTypeString && !pdesc->IsArray && comp->pcls->Defaults) {
        char **slot = (char **)(comp->pUserData + pdesc->Offset);
        char const *initial = *(char const *const *)((char const *)comp->pcls->Defaults + pdesc->Offset);
        if (initial && *slot == initial) *slot = strdup(initial);
      }
      properties[index] = property;
      PROP_SetFlag(property, PF_PROPERTY_TYPE);
      PROP_SetValuePtr(property, comp->pUserData + pdesc->Offset);
      return TRUE;
    }
  }
  return comp->next && CMP_SetProperty(comp->next, property);
}

lpcString_t
CMP_GetClassName(struct component* hcmp)
{
  return hcmp->pcls->ClassName;
}

static bool_t
_TriggerNumber(struct PropertyType const *field, void const *data, long double *value)
{
  if (field->DataType == kDataTypeFloat) {
    if (field->DataSize == sizeof(float)) {
      float number;
      memcpy(&number, data, sizeof(number));
      *value = number;
      return TRUE;
    }
    if (field->DataSize == sizeof(double)) {
      double number;
      memcpy(&number, data, sizeof(number));
      *value = number;
      return TRUE;
    }
    return FALSE;
  }
  if (field->DataType == kDataTypeBool) {
    bool_t number = FALSE;
    if (field->DataSize != sizeof(number)) return FALSE;
    memcpy(&number, data, sizeof(number));
    *value = !!number;
    return TRUE;
  }
  if (field->DataType != kDataTypeInt && field->DataType != kDataTypeEnum) return FALSE;
  if (field->DataSize != sizeof(int32_t)) return FALSE;
  if (field->IsUnsigned) {
    uint32_t number;
    memcpy(&number, data, sizeof(number));
    *value = number;
  } else {
    int32_t number;
    memcpy(&number, data, sizeof(number));
    *value = number;
  }
  return TRUE;
}

static bool_t
_TriggerExpectedNumber(struct PropertyType const *field, char const *text, long double *value)
{
  if (field->DataType == kDataTypeEnum) {
    int number = 0;
    if (!parse_property(text, field, &number)) return FALSE;
    *value = number;
    return TRUE;
  }
  if (field->DataType == kDataTypeBool) {
    if (!strcasecmp(text, "true") || !strcmp(text, "1")) *value = 1;
    else if (!strcasecmp(text, "false") || !strcmp(text, "0")) *value = 0;
    else return FALSE;
    return TRUE;
  }
  char *end = NULL;
  errno = 0;
  if (field->DataType == kDataTypeInt) {
    long long number = strtoll(text, &end, 10);
    if (field->IsUnsigned ? (number < 0 || number > UINT32_MAX)
                          : (number < INT32_MIN || number > INT32_MAX)) return FALSE;
    *value = number;
  } else if (field->DataType == kDataTypeFloat) {
    *value = field->DataSize == sizeof(double) ? strtod(text, &end) : strtof(text, &end);
    if (!isfinite(*value)) return FALSE;
  } else return FALSE;
  if (errno || end == text) return FALSE;
  while (isspace((unsigned char)*end)) end++;
  return !*end;
}

static bool_t
_TriggerConditionMatches(struct ClassDesc const *cls, lParam_t args,
                         lpcString_t argument, lpcString_t value,
                         enum MessageComparison comparison)
{
  if (!cls || !args || !argument || !*argument || !value ||
      cls->ParentClasses[0] != ID_SendMessageAction) return FALSE;
  FOR_LOOP(i, cls->NumProperties) {
    struct PropertyType const *field = &cls->Properties[i];
    if (strcmp(field->Name, argument)) continue;
    if (field->IsArray || field->IsPointer) return FALSE;
    void const *actual = (char const *)args + field->Offset;
    if (field->DataType == kDataTypeString) {
      if (comparison != kMessageComparisonEqual && comparison != kMessageComparisonNotEqual)
        return FALSE;
      lpcString_t text = *(lpcString_t const *)actual;
      bool_t equal = text && !strcmp(text, value);
      return comparison == kMessageComparisonEqual ? equal : !equal;
    }
    long double actualNumber, expectedNumber;
    if (!_TriggerNumber(field, actual, &actualNumber) ||
        !_TriggerExpectedNumber(field, value, &expectedNumber)) return FALSE;
    switch (comparison) {
    case kMessageComparisonEqual: return actualNumber == expectedNumber;
    case kMessageComparisonNotEqual: return actualNumber != expectedNumber;
    case kMessageComparisonLessThan: return actualNumber < expectedNumber;
    case kMessageComparisonLessThanOrEqual: return actualNumber <= expectedNumber;
    case kMessageComparisonGreaterThan: return actualNumber > expectedNumber;
    case kMessageComparisonGreaterThanOrEqual: return actualNumber >= expectedNumber;
    default: return FALSE;
    }
  }
  return FALSE;
}

static bool_t
_TriggerArgumentMatches(struct MessageTrigger *message, uint32_t id, lParam_t args)
{
  int count = message->NumConditions;
  bool_t shorthand = message->Argument && *message->Argument;
  if (!count && !shorthand) return TRUE;
  struct ClassDesc const *cls = OBJ_FindClassW(id);
  bool_t all = message->ConditionMode == kMessageConditionModeAll;
  if (shorthand) {
    bool_t one = _TriggerConditionMatches(cls, args, message->Argument, message->Equals,
                                          kMessageComparisonEqual);
    if (all && !one) return FALSE;
    if (!all && one) return TRUE;
  }
  struct Object **conditions = (struct Object **)message->Conditions;
  for (int i = 0; i < count; i++) {
    struct MessageCondition const *condition = GetMessageCondition(conditions[i]);
    bool_t one = condition && _TriggerConditionMatches(cls, args, condition->Argument,
                                          condition->Value, condition->Comparison);
    if (all && !one) return FALSE;
    if (!all && one) return TRUE;
  }
  return all;
}

static bool_t
_DispatchMessageTrigger(struct Object *object, struct Object *host,
                        struct Object *source, uint32_t id, lParam_t args)
{
  struct MessageTrigger *message = GetMessageTrigger(object);
  if (!message) return FALSE;
  struct EventTrigger *event = GetEventTrigger(object);
  lpcString_t name = event && event->RoutedEvent ? event->RoutedEvent : message->Message;
  if (!name || !*name || fnv1a32(name) != id) return FALSE;
  struct Trigger *trigger = GetTrigger(object);
  if (!trigger || trigger->_firing || !trigger->Enabled || !trigger->Condition ||
      (object == host && (trigger->_host || id == ID_Trigger_Triggered)) ||
      (object != host && (!trigger->_active || trigger->_host != host))) return FALSE;
  if (message->MessageSource && *message->MessageSource &&
      OBJ_FindByPath(host, message->MessageSource) != source) return FALSE;
  if (!_TriggerArgumentMatches(message, id, args)) return FALSE;
  bool_t handled = message->SetMessageHandled;
  OBJ_AddRef(object);
  _SendMessage(object, Trigger, Triggered, .Sender = host);
  OBJ_ReleaseRef(object);
  return handled;
}

LRESULT
OBJ_DispatchTriggers(struct Object *host, struct Object *source, uint32_t id, lParam_t args)
{
  if (!host || !(host->flags & OF_HAS_TRIGGERS) ||
      id == ID_Object_Release || id == ID_Object_Destroy) return FALSE;
  bool_t handled = _DispatchMessageTrigger(host, host, source, id, args);
  struct TriggerList list = Trigger_GetList(host);
  FOR_LOOP(i, list.count) {
    struct Object *object = list.items[i];
    if (object && _DispatchMessageTrigger(object, host, source, id, args)) handled = TRUE;
  }
  // Hit testing returns an object pointer. A boolean cannot stand in for a hit.
  return id == ID_Node_HitTest ? FALSE : handled;
}

LRESULT
OBJ_SendMessageFrom(struct Object *pobj, struct Object *source, uint32_t MsgID,
                    wParam_t wParam, lParam_t lParam)
{
  if (!pobj) return FALSE;
  if (MsgID == ID_Object_Start) {
    uint32_t flags = OBJ_GetFlags(pobj);
    if (flags & OF_STARTED) return FALSE;
    OBJ_SetFlags(pobj, flags | OF_STARTED);
    // XML siblings declared after an observer are now available.
    FOR_EACH_OBJECT(child, pobj) Trigger_RefreshSources(child);
  }
  if (MsgID == ID_Object_Animate) {
    OBJ_SetFlags(pobj, OBJ_GetFlags(pobj) & ~OF_ANIMATE_QUEUED);
    OBJ_DispatchTriggers(pobj, source, MsgID, lParam);
    return OBJ_AnimateComponents(pobj, wParam, lParam);
  }
  if (MsgID == ID_Object_Start || MsgID == ID_Object_Attached) Trigger_SetHost(pobj, TRUE);
  if (MsgID == ID_Object_Destroy) Trigger_SetHost(pobj, FALSE);
  LRESULT result = FALSE;
  for (struct component *cmp = pobj->components; cmp && !result; ) {
    struct component *next = cmp->next;
    if (cmp->pcls->ObjProc)
      result = cmp->pcls->ObjProc(pobj, cmp->pUserData, MsgID, wParam, lParam);
    cmp = next;
  }
  LRESULT handled = OBJ_DispatchTriggers(pobj, source, MsgID, lParam);
  if (MsgID == ID_Object_Detached) Trigger_SetSubtree(pobj, FALSE);
  return result ? result : handled;
}

LRESULT
OBJ_SendMessageW(struct Object *pobj, uint32_t MsgID, wParam_t wParam, lParam_t lParam)
{
  return OBJ_SendMessageFrom(pobj, pobj, MsgID, wParam, lParam);
}

LRESULT
OBJ_SendMessage(struct Object *pobj, lpcString_t Msg, wParam_t wParam, lParam_t lParam)
{
  return OBJ_SendMessageW(pobj, fnv1a32(Msg), wParam, lParam);
}

// Drops the object's queued messages. A queued Object.Animate goes with them,
// so the next OBJ_RequestAnimate must post a new one.
void
OBJ_RemoveFromQueue(struct Object *pobj)
{
  axRemoveFromQueue(pobj);
  OBJ_SetFlags(pobj, OBJ_GetFlags(pobj) & ~OF_ANIMATE_QUEUED);
}

void
OBJ_RequestAnimate(struct Object *pobj)
{
  if (!pobj) return;
  uint32_t flags = OBJ_GetFlags(pobj);
  if (flags & OF_ANIMATE_QUEUED) return;
  OBJ_SetFlags(pobj, flags | OF_ANIMATE_QUEUED);
  axPostMessageW(pobj, ID_Object_Animate, 0, NULL);
}

void*
CMP_GetUserData(struct component* component)
{
  return component->pUserData;
}

void*
OBJ_GetComponent(struct Object *pobj, uint32_t id)
{
  if (id == ID_StyleController && pobj->style_component) return pobj->style_component->pUserData;
  FOR_EACH_LIST(struct component, cmp, pobj->components)
  {
    if (cmp->pcls->ClassID == id) {
      if (id == ID_StyleController) pobj->style_component = cmp;
      return cmp->pUserData;
    }
  }
  return NULL;
}

void
OBJ_ReleaseComponents(struct Object *pobj)
{
  pobj->style_component = NULL;
  PROP_InvalidateBindingPaths();
  FOR_EACH_LIST(struct component, cmp, pobj->components)
  {
    AnimationDispatch_Forget(cmp);
    free(cmp);
  }
}

void
CMP_Detach(void* userdata)
{
  if (!userdata) return;
  PROP_InvalidateBindingPaths();
  // pUserData is a flexible array member at the end of struct component.
  // Subtract its offset to recover the containing struct component pointer.
  struct component *self = (struct component*)((char*)userdata - offsetof(struct component, pUserData));
  struct Object *pobj = self->pobj;
  if (pobj->style_component == self) pobj->style_component = NULL;
  REMOVE_FROM_LIST(struct component, self, pobj->components);
  AnimationDispatch_Forget(self);
  free(self);
}

struct Object *
CMP_GetObject(void const* udata)
{
  if (udata == NULL) {
    return NULL;
  }
  struct component const *cmp = udata - offsetof(struct component, pUserData);
  return cmp->pobj;
}

void
OBJ_EnumObjectClasses(struct Object *pobj,
                      void (*fnProc)(struct ClassDesc const *, void*),
                      void* param)
{
  FOR_EACH_LIST(struct component, cmp, pobj->components) {
    fnProc(cmp->pcls, param);
  }
}

extern int write_property(lua_State *L, struct PropertyType const* prop, void const* valueptr);

bool_t
OBJ_PushClassProperty(lua_State *L, struct Object *object, uint32_t id)
{
  FOR_EACH_LIST(struct component, cmp, object->components) {
    FOR_LOOP(i, cmp->pcls->NumProperties) {
      struct PropertyType const *pdesc = &cmp->pcls->Properties[i];
      if (pdesc->ShortIdentifier == id) {
        if (pdesc->IsInherited) {
          void *value = calloc(1, pdesc->DataSize);
          if (value && OBJ_ReadProperty(object, pdesc->FullIdentifier, value)) {
            write_property(L, pdesc, value);
            free(value);
            return TRUE;
          }
          free(value);
        }
        write_property(L, pdesc, cmp->pUserData + pdesc->Offset);
        return TRUE;
      }
    }
  }
  return FALSE;
}


struct PropertyType const *
MSG_FindByShortID(struct Object *obj, uint32_t ident)
{
  FOR_EACH_LIST(struct component, cmp, obj->components) {
    FOR_LOOP(i, cmp->pcls->NumProperties) {
      struct PropertyType const *msg = &cmp->pcls->Properties[i];
      if (msg->DataType == kDataTypeEvent && msg->ShortIdentifier == ident) {
        return msg;
      }
    }
  }
  return 0;
}

bool_t
OBJ_IsPrefabView(struct Object const *object)
{
  FOR_EACH_LIST(struct component, cmp, object ? object->components : NULL) {
    switch (cmp->pcls->ClassID) {
      case 0xe741d328: /* ID_PrefabView2D */
      case 0x8d451711: /* ID_PrefabView3D */
        return TRUE;
    }
  }
  return FALSE;
}
