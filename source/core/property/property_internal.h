#ifndef __PROPERTY_INTERNAL_H__
#define __PROPERTY_INTERNAL_H__

#include <source/core/core_local.h>

/* struct Binding is defined in generated/core/core.h (the Binding component).
 * That same struct is used as the runtime binding node on struct Property.
 * Fields relevant here:
 *   token       — compiled VM token tree
 *   property    — back-pointer to the owning Property
 *   Expression  — original source text (const char*, set by PROP_SetBinding)
 *   updateFrame — last frame this binding ran
 */

#define ID_ContentOffset 0x35a57c45

static size_t psize[] = {
  [kDataTypeBool] = sizeof(bool_t),
  [kDataTypeInt] = sizeof(int),
  [kDataTypeEnum] = sizeof(int),
  [kDataTypeFloat] = sizeof(float),
  [kDataTypeString] = sizeof(char*),
  [kDataTypeEvent] = sizeof(void*),
  [kDataTypeStruct] = 0,
  [kDataTypeColor] = sizeof(struct color),
  [kDataTypeObject] = sizeof(struct Object *),
};

struct Property
{
  struct Property*           next;
  struct Binding*            binding;
  struct Property*           specializedBase;
  struct StatePropertyOverride *stateOverride;
  struct Trigger*            watchers;
  struct target_interpolation *interpolation;
  struct Object*             object;
  struct PropertyType const *pdesc;
  void*                      value;
  uint32_t                   flags;
  uint32_t                   changeCallback; // Lua registry reference for the change callback function
  uint32_t                   updateFrame;
  char*                      handlerName; // Declarative controller function; registry references stay runtime-only.
  bool_t                     handlerOverride;
  bool_t                     bindingEvaluated;
  bool_t                     bindingEvaluating;
  uint64_t                   bindingPaths;
  uint64_t                   bindingData;
};

/* The component slot always holds the visible value. Each layer owns the
 * value immediately below it. Only the bottom slot receives authored writes. */
struct StatePropertyOverride {
  struct StatePropertyOverride *next;
  void *owner;
  void *base;
  struct Property **weakSlot;
};

void *PROP_BaseSlot(struct Property const *property);
struct StatePropertyOverride *PROP_FindStateOverride(struct Property const *property, void *owner);
void const *PROP_GetOwnerValue(struct Property const *property, void *owner);
bool_t PROP_BeginStateOverride(struct Property *property, void *owner);
bool_t PROP_SetStateOverride(struct Property *property, void *owner, void const *value);
bool_t PROP_EndStateOverride(struct Property *property, void *owner);
bool_t PROP_HasStateOverride(struct Property const *property);
void const *PROP_GetStateBaseValue(struct Property const *property, void *owner);
void PROP_DiscardStateOverride(struct Property *property);
bool_t PROP_StateOverrideConflicts(struct Property const *property);

static inline bool_t
PROP_HasHandler(struct Property const *property)
{
  return (property->flags &
      (PF_HASCHANGECALLBACK | PF_USED_IN_STATE_MANAGER | PF_USED_IN_TRIGGER)) != 0;
}

void const *PROP_GetRawValueSlot(struct Property const *property);
bool_t _AssignCallback(lua_State* L, struct Property *property);
void PROP_FireNotification(lua_State* L, struct Property *property, struct Object *object);
void PROP_NotifyChanged(struct Property *property);
bool_t PROP_ChangeTarget(struct Property *property, void const *source);
void PROP_StopInterpolation(struct Property *property, void *destination);
void PROP_BindingDataChanged(void);
struct Property *PROP_ResolveBindingSource(struct Object *object, struct token *token);
bool_t PROP_WriteBindingSource(struct Property *property);
bool_t PROP_CanWriteBindingSource(struct Property const *target, struct Property const *source);
bool_t PROP_RunBindingProgram(struct Property *property, struct token *token, struct vm_register *output);
bool_t PROP_BindHandler(struct Property *property, char const *name);

#endif /* __PROPERTY_INTERNAL_H__ */
