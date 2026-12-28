#ifndef __ORCA_H__
#define __ORCA_H__

#include "orcadef.h"
#include "scene_format.h"

#include <libs/platform/platform.h>
#include <stddef.h>

typedef struct lua_State lua_State;

struct renderer;
struct game;
struct localization;
struct uniform;
struct AXbuffer;
struct ViewEntity;
struct ViewDef;
struct view_camera;
struct Package;
struct token;

struct _xmlDoc;
struct _xmlNode;

typedef uint32_t propertyID_t;
typedef uint32_t messageID_t;
typedef uint32_t classID_t;
typedef uint32_t event_t;

typedef int (*structParserFn_t)(const char* str, void* dst, size_t size);

#include <assert.h>
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>

#include "orcaerror.h"
#include "shared.h"

#define CONSOLE_WIDTH 128
#define CONSOLE_HEIGHT 256
#define CONSOLE_CHAR_WIDTH 8
#define CONSOLE_CHAR_HEIGHT 16

#define STRINGIZE(x) #x
#define TO_STRING(x) STRINGIZE(x)

enum message_type
{
  kMessageTypeNormal,
  kMessageTypeError,
  kMessageTypeWarning,
};

struct network_service
{
  char ipaddr[16];
  int port;
  int sockfd;
  int stopped;
  int last_poll_time;
  void (*read)(struct network_service* ptr);
  struct network_service* next;
};

enum token_type
{
  tok_identifier,
  tok_assign,
  tok_call,
  tok_argument,
  tok_constant,
  tok_string,
  tok_count
};

#define TOKEN_MAX_ARGS 4
struct vm_register;
struct token
{
  struct token* next;
  struct token* args[TOKEN_MAX_ARGS];
  struct Object *rootnode;
  /* Resolved paths are borrowed only while the binding graph generation matches. */
  struct Object *pathOwner;
  struct Object *pathDataRoot;
  struct Property *pathProperty;
  uint64_t pathGeneration;
  struct {
    int component;
    struct Property *property;
    handle_t animation;
    bool_t (*func)(struct token* token,
                   struct vm_register* regs,
                   struct Object *object,
                   struct vm_register* output);
  } cache;
  uint32_t reg;
  uint32_t attr;
  bool_t oneway;
  bool_t inbrackets;
  enum token_type type;
  char text[4];
};


/* Internal binding graph invalidation; never dereference a cached path first. */
ORCA_API void PROP_InvalidateBindingPaths(void);
ORCA_API uint64_t PROP_BindingGeneration(void);
/* Bracket building or releasing an object no binding can reach, such as a
   transient message action; nested calls are counted. */
ORCA_API void PROP_SuspendBindingInvalidation(bool_t suspend);

#define SV_PostMessage(OBJ, MSG, _W, _L) \
axPostMessageW(OBJ, fnv1a32(MSG), _W, _L);

/** Queue an independent payload copy. Reflected event fields retain Objects and
 * copy strings/nested structs; unsupported dynamic arrays reject the message.
 * Without reflection only the supplied bytes are copied, so embedded pointers
 * remain borrowed. The source buffer itself is always borrowed by this call.
 * The target handle is borrowed independently from payload field ownership. */
ORCA_API void
axPostMessageDataW(void *hobj, uint32_t event, uint32_t wparam,
                   void const *lparam, size_t size);

/*
 Fowler–Noll–Vo hash function
 */

INLINE uint32_t
fnv1a32(lpcString_t str)
{
  uint32_t value = 0x811c9dc5;
  for (; *str; str++) {
    value ^= *str;
    value *= 0x1000193;
  }
  return value;
}

INLINE uint32_t
fnv1a32_range(lpcString_t from, lpcString_t to)
{
  uint32_t value = 0x811c9dc5;
  for (; from != to; from++) {
    value ^= *from;
    value *= 0x1000193;
  }
  return value;
}

/*
 Basic memory operations
 */

INLINE void*
_zero_alloc(lpcString_t file, uint32_t line, size_t size)
{
  //    Con_Error("%d", size);
  //    if (size == 6553600) {
  //        int a =0 ;
  //    }
  //    Con_Error("%s:%d %d\n", file, line, (int)size);
  //    static int a = 0;
  //    if (rand() % 2) {
  //        return NULL;
  //    }
  void* mem = malloc(size);
  memset(mem, 0, size);
  return mem;
}

/*
 Property flags
 */

enum
{
  PF_USED_IN_TRIGGER = (1 << 1),
  PF_USED_IN_STATE_MANAGER = (1 << 2),
  PF_MODIFIED = (1 << 3),
  PF_HAS_SOURCE = (1 << 4),
  PF_HASCHANGECALLBACK = (1 << 5),
  PF_SPECIALIZED = (1 << 6),
  PF_PROPERTY_TYPE = (1 << 7),
  PF_NOTIFICATION_QUEUED = (1 << 8), // notification is queued as PropertyChangedMessage
  PF_OWNS_STORAGE = (1 << 11), // property->value is object-owned heap storage
  PF_OWNS_OBJECT_CHILD = (1 << 12), // table-created Object value is parented
  PF_DATA_FIELD = (1 << 13), // property belongs to a schema-generated entity class
  PF_STYLED = (1 << 14), // value was last written by a stylesheet rule, not authored inline
};

#define ON_CHANGED_CALLBACK "on%sChanged"
#define PROPERTY_TYPE_MASK ((1 << 8) - 1)

#define FOR_EACH_PROPERTY(VARIABLE, LIST) \
  for (struct Property *VARIABLE = LIST; VARIABLE; \
       VARIABLE = PROP_GetNext(VARIABLE))

/*
 Property data structures
 */

#include <core/core.h>

/** Queue an owned copy of the message payload with an explicit route. */
ORCA_API void
axPostMessageRoutedDataW(void *hobj, uint32_t event, uint32_t wparam,
                         void const *lparam, size_t size, enum MessageRouting route);

/** Return explicit routing metadata attached to a queued message, if present. */
ORCA_API bool_t
axGetMessageRouting(struct AXmessage const *message, enum MessageRouting *route);

typedef LRESULT (*core_route_dispatch_fn)(void *context, struct Object *current,
                                           struct Object *target, uint32_t message,
                                           wParam_t wparam, lParam_t lparam);
/** Dispatch along a snapshot of the original target-to-root path. */
ORCA_API LRESULT
core_RouteObjectMessage(struct Object *target, enum MessageRouting route,
                        uint32_t message, wParam_t wparam, lParam_t lparam,
                        core_route_dispatch_fn dispatch, void *context);

ORCA_API struct Object *
OBJ_Create(uint32_t class_id);

ORCA_API void
PROP_RunAllPrograms(struct Object *root);

ORCA_API bool_t
PROP_Update(struct Property *);

ORCA_API void
PROP_SetValue(struct Property *, void const* source);

/* Copies the string; NULL clears the value while notifying bindings. */
ORCA_API void
PROP_SetStringValue(struct Property *, char const* source);

ORCA_API void
PROP_SetDirty(struct Property *property);

ORCA_API bool_t
PROP_IsNull(struct Property const *);

ORCA_API uint32_t
PROP_GetFlags(struct Property const *);

ORCA_API void
PROP_SetFlag(struct Property *, uint32_t value);

ORCA_API void
PROP_Clear(struct Property *);

ORCA_API uint32_t
PROP_GetLongIdentifier(struct Property const *);

ORCA_API struct Property *
PROP_GetNext(struct Property const *);

ORCA_API void const*
PROP_GetValue(struct Property const *);

ORCA_API enum DataType
PROP_GetType(struct Property const *);

ORCA_API uint32_t
PROP_GetSize(struct Property const *);

ORCA_API bool_t
PROP_HasProgram(struct Property *);

/* Returns the original binding expression string as passed to PROP_SetBinding,
 * or NULL if the property has no binding or was set before this was introduced. */
ORCA_API lpcString_t
PROP_GetBindingExpression(struct Property const *p);

ORCA_API lpcString_t
PROP_GetUserData(struct Property const *);

ORCA_API lpcString_t
PROP_GetName(struct Property const *);

ORCA_API lpcString_t
PROP_GetComponentName(struct Property const *property);

ORCA_API void
PROP_ClearSpecialized(struct Property *list);

ORCA_API struct PropertyType const *
PROP_GetDesc(struct Property const *prop);

ORCA_API void
PROP_Print(struct Property *p, LPSTR buffer, uint32_t len);

/* Format any property value to a human-readable string suitable for XML
 * attribute serialization. Returns TRUE on success.  Returns FALSE (and
 * leaves buf empty) for non-serializable types (kDataTypeObject,
 * kDataTypeEvent) and for NULL values.  kDataTypeStruct fields are
 * formatted recursively using OBJ_FindStructDesc. */
ORCA_API bool_t
OBJ_FormatPropertyValue(struct PropertyType const *pd,
                        void const *value,
                        LPSTR buf,
                        uint32_t len);

ORCA_API struct Property *
PROP_Create(lua_State*,struct Object *,struct PropertyType const *);

ORCA_API uint32_t
GetPropertyHandleType(lpcString_t szType);

typedef void (*EnumPropertyTypeProc)(lpcString_t, void*);
typedef void (*EnumAliasProc)(lpcString_t, lpcString_t, void*);
ORCA_API bool_t UI_EnumObjectAliases(struct Object *object, EnumAliasProc, void* args);

#define PROP_CopyValue(property, dest) memcpy(dest, PROP_GetValue(property), PROP_GetSize(property))

/*
 Object helper macros
 */

#define OBJ_CLASS(VAR, CLASS) (OBJ_GetClass(VAR) == ID_##CLASS)

// clang-format off

#define OBJ_GetScriptHandle(OBJECT) (*(uint32_t *)OBJ_GetPointer(OBJECT, GNP_SCRIPTHANLDE, 0))

// clang-format on

//#define KANZI_SUPPORT

#define FOR_EACH_OBJECT(var, parent)                                           \
  for (struct Object *var = OBJ_GetFirstChild(parent), \
    *next = var ? OBJ_GetNext(var) : NULL; \
    var; var = next, next = next ? OBJ_GetNext(next) : NULL)

#ifdef KANZI_SUPPORT
#define FOR_EACH_LAYOUTABLE(var, parent)                                       \
  FOR_EACH_OBJECT(var, parent)                                                 \
    if (GetNode2D(var))
#else
#define FOR_EACH_LAYOUTABLE(var, parent)                                       \
  FOR_EACH_OBJECT(var, parent)                                                 \
    if (GetNode2D(var) && !OBJ_IsHidden(var))
#endif

#define FOR_EACH_CHILD(object, func, ...)                                      \
  FOR_EACH_OBJECT(child, object) func(child, ##__VA_ARGS__)

typedef LRESULT (*objectProc_t)(struct Object *, void*, uint32_t, wParam_t, lParam_t);

#ifndef ID_Node_IsVisible
#define ID_Node_IsVisible 0xa03cfb85 // Node.IsVisible
#endif
#define OBJ_IsHidden(OBJECT) (OBJ_SendMessageW(OBJECT, ID_Node_IsVisible, 0, NULL) == FALSE)

#define kEventResumeCoroutine 0x3cc3febc
#define kEventStopCoroutine 0xf13ac065
#define kEventReadCommands 0x23d83fd3
#define kEventClearReference 0xe2c8d5d7

#define EVENT_PTR(NAME) NAME##MsgPtr

//typedef struct Object ** EVENT_PTR(HitTest);

#define OF_UPDATED_ONCE (1 << 0)
#define OF_LOADED_FROM_PREFAB (1 << 2)
#define OF_ACTIVATED (1 << 3)
#define OF_TEMPLATE (1 << 4)
#define OF_DIRTY (1 << 5)
#define OF_SCROLL (1 << 6)
#define OF_RENDERED (1 << 7)
#define OF_TABSTOP (1 << 8)
#define OF_HOVERABLE (1 << 9)
#define OF_SELECTED (1 << 10)
#define OF_EXPANDED_IN_DEBUG (1 << 11)
#define OF_NOACTIVATE (1 << 12)
#define OF_ANIMATE_QUEUED (1 << 13)
#define OF_STARTED (1 << 14)
#define OF_CHECKED (1 << 15)
#define OF_INDETERMINATE (1 << 16)
#define OF_DISABLED (1 << 17)
/* Built by its owning control (for example a CheckBox indicator). Serializers
   skip it, so a cloned template gets fresh parts instead of a second copy. */
#define OF_NATIVE_PART (1 << 18)
#define OF_POINTER_CAPTURE (1 << 20) // Route dragging and release to the focused control.
#define OF_HAS_TRIGGERS (1 << 19) // message trigger component or Node.Triggers array

struct PropertyShorthandTarget
{
  lpcString_t Name; // field name accepted by table-based shorthand assignment
  uint32_t PropertyID; // full identifier of the atomic property this field writes
  uint32_t Offset; // offset of the field inside the shorthand struct
  uint64_t PresentBit; // bit set by generated parsers when this field was supplied
};

struct PropertyShorthand
{
  lpcString_t Name; // shorthand name, e.g. Margin or Font
  lpcString_t Category; // owning class/category, e.g. Node or TextRun
  lpcString_t TypeString; // struct parser/type name, e.g. Thickness
  uint32_t ShortIdentifier; // hash of Name
  uint32_t FullIdentifier; // hash of Category.Name
  uint32_t StructSize; // sizeof(struct TypeString)
  struct PropertyShorthandTarget const *Targets;
  uint32_t NumTargets;
};

struct ClassDesc
{
  objectProc_t ObjProc; // pointer to the main message handling function for this class, used for dispatching messages to objects of this class
  struct PropertyType const *Properties; // pointer to an array of property descriptors, should be sorted by long identifier for efficient lookup
  struct PropertyShorthand const *Shorthands; // pointer to generated shorthand descriptors that unfold into atomic properties
  lpcString_t ClassName; // human-readable name of the class, used for debugging and editor display, should be unique across all classes
  lpcString_t DefaultName; // string used for naming objects of this class when no name is provided, should be unique across all classes
  lpcString_t ContentType; // optional string describing the type of content this class represents, used for auto-detecting packages and for editor filtering
  lpcString_t Xmlns; // optional XML namespace associated with this class, used for auto-detecting packages
  uint32_t ParentClasses[16]; // array of class IDs of parent classes, used for inheritance and type checking, should be ordered from most derived to least derived
  uint32_t NumProperties; // number of properties defined directly on this class, used for iterating over properties and for calculating offsets of properties in the object struct
  uint32_t NumShorthands; // number of shorthand descriptors defined directly on this class
  uint32_t ClassID; // hash of the class name, used for quick comparisons and lookups, should be unique across all classes
  uint32_t ClassSize; // size of the class itself excluding components, used for calculating offsets of components and properties
  uint32_t MemorySize; // total size of an instance of this class including components, used for memory allocation
  void const *Defaults; // pointer to a struct containing default values for properties of this class, used for resetting to defaults and for inheriting default values in subclasses
};

struct StructDesc
{
  lpcString_t StructName; // human-readable name of the struct, used for XML and Lua construction
  struct PropertyType const *Properties; // pointer to an array of field descriptors
  structParserFn_t Parser; // optional string parser for XML/Lua/style shorthand values
  uint32_t NumProperties; // number of fields in the struct
  uint32_t StructSize; // size of the struct in bytes
};

struct component;

ORCA_API void
OBJ_RegisterFileLoader(const char* extension, struct Object* (*fn)(int argc, const char* argv[]));

ORCA_API struct Property *
OBJ_FindShortProperty(struct Object *object, uint32_t short_id);

ORCA_API struct Property *
OBJ_FindLongProperty(struct Object *object, uint32_t long_id);

ORCA_API bool_t
OBJ_ReadProperty(struct Object *object, uint32_t long_id, void *output);

ORCA_API LRESULT
OBJ_SendMessage(struct Object *, lpcString_t, wParam_t, lParam_t);

ORCA_API LRESULT
OBJ_SendMessageW(struct Object *, uint32_t, wParam_t, lParam_t);

// Keep the originating node when a dispatcher delivers a routed message.
ORCA_API LRESULT
OBJ_SendMessageFrom(struct Object *receiver, struct Object *source, uint32_t, wParam_t, lParam_t);

ORCA_API LRESULT
OBJ_DispatchTriggers(struct Object *receiver, struct Object *source, uint32_t, lParam_t);

// A message taken from the queue holds its target until it is dispatched:
// should the object lose its last reference meanwhile, from script garbage
// collection or the dispatch itself, it is freed when the message is done.
ORCA_API void
OBJ_BeginMessage(void *target);

ORCA_API void
OBJ_EndMessage(void *target);

ORCA_API uint32_t
OBJ_GetUniforms(struct Object *, struct uniform*);

ORCA_API void*
CMP_GetUserData(struct component*);

ORCA_API bool_t
SV_RegisterMessageProc(LRESULT (*proc)(lua_State*, struct AXmessage*));

ORCA_API bool_t
SV_UnregisterMessageProc(LRESULT (*proc)(lua_State*, struct AXmessage*));

ORCA_API bool_t
SV_DispatchMessage(lua_State*, struct AXmessage*);

ORCA_API uint32_t
OBJ_AddRef(struct Object *);

ORCA_API uint32_t
OBJ_ReleaseRef(struct Object *);

ORCA_API void*
OBJ_GetComponent(struct Object *pobj, uint32_t class_id);

ORCA_API bool_t
OBJ_FindControllerFunction(lua_State *L, struct Object *obj, const char *name);

ORCA_API struct Property *
OBJ_GetPropertyAtIndex(struct Object *object, uint32_t classid,
                       size_t classsize, uint32_t index);

ORCA_API struct Object *
CMP_GetObject(void const*);

ORCA_API struct component*
OBJ_AddComponent(struct Object *, uint32_t class_id);

typedef int
(*propertyParser_t)(lua_State*,struct Object *,lpcString_t,lpcString_t);

ORCA_API bool_t
OBJ_RegisterClass(struct ClassDesc const *);

ORCA_API bool_t
OBJ_UnregisterClass(uint32_t class_id);

ORCA_API struct ClassDesc const *
OBJ_FindClass(lpcString_t);

ORCA_API bool_t
OBJ_RegisterStructDesc(struct StructDesc *);

ORCA_API struct StructDesc const *
OBJ_FindStructDesc(lpcString_t);

// Register a pure-C string parser for a named struct type.
// The parser should write the parsed value to dst (of size `sz`) and return TRUE on success.
ORCA_API void
OBJ_RegisterStructParser(const char* type_name,
                         structParserFn_t fn);

// Parse a struct of the given type name from a string using a registered C parser.
// Returns TRUE on success, FALSE if no parser is registered or parsing fails.
ORCA_API int
OBJ_ParseStruct(const char* type_name, const char* str, void* dst, size_t sz);

ORCA_API void
OBJ_SetStructParseMask(uint64_t mask);

ORCA_API uint64_t
OBJ_GetStructParseMask(bool_t *valid);

ORCA_API void
CORE_RegisterFontFamily(lpcString_t name, lpcString_t path);

ORCA_API lpcString_t
CORE_FindFontFamily(lpcString_t name);

ORCA_API struct ClassDesc const *
OBJ_FindClassW(uint32_t);

ORCA_API bool_t
OBJ_RegisterPropertyType(struct PropertyType const *pt);

// Declares the attached property type `{owner}.{decl->Name}` on behalf of the
// object that defines it; a NULL owner keeps decl->Category.
ORCA_API bool_t
OBJ_DeclarePropertyType(struct PropertyType const *decl, lpcString_t owner);

ORCA_API struct PropertyShorthand const *
OBJ_FindPropertyShorthand(uint32_t ident);

ORCA_API bool_t
OBJ_RegisterPropertyShorthand(struct PropertyShorthand const *sh);

ORCA_API struct PropertyShorthand const *
OBJ_FindImplicitShorthand(struct Object *object, lpcString_t name);

ORCA_API struct PropertyShorthand const *
OBJ_FindExplicitShorthand(struct Object *object, lpcString_t name);

ORCA_API bool_t
OBJ_SetShorthandValueFromString(struct Object *object,
                                lpcString_t name,
                                lpcString_t value);

ORCA_API bool_t
OBJ_SetShorthandValueFromStruct(struct Object *object,
                                lpcString_t name,
                                void *value);

ORCA_API bool_t
OBJ_SetShorthandValueFromLua(lua_State *L,
                             struct Object *object,
                             lpcString_t name,
                             int value_idx);

ORCA_API bool_t
OBJ_PushShorthandValue(lua_State *L,
                       struct Object *object,
                       lpcString_t name);

ORCA_API void
OBJ_EnumClasses(uint32_t superclass, void (*fnProc)(struct ClassDesc const *, void*), void*);

ORCA_API void
OBJ_EnumObjectClasses(struct Object *pobj,
                      void (*fnProc)(struct ClassDesc const *, void*),
                      void* param);

ORCA_API void
OBJ_EnumClassProperties(struct Object *object,
                        void (*fnProc)(struct Object const *,
                                       struct PropertyType const *,
                                       struct ClassDesc const *,
                                       void const*,
                                       void*),
                        void* parm);

/*
 File system access
 */

#define IDMESHHEADER MAKE_FOURCC('M', 'E', 'S', 'H')

typedef char path_t[MAX_OSPATH];

struct file {
  uint32_t size;
  byte_t data[];
};

typedef struct reqArg {
  shortStr_t name;
  char value[1024]; /* percent-decoded; long enough for binding expressions */
} reqArg_t;

struct Package;

ORCA_API struct file* FS_LoadFile(lpcString_t);
ORCA_API HRESULT FS_FreeFile(struct file*);

/* Request, poll and consume on the engine thread. A successful poll consumes
 * the handle, including on failure (result == NULL). Cancellation is final. */
struct SceneLoad;
ORCA_API struct SceneLoad *FS_BeginSceneLoad(lpcString_t path);
ORCA_API bool_t FS_PollSceneLoad(struct SceneLoad *load, struct Object **result);
ORCA_API void FS_CancelSceneLoad(struct SceneLoad *load);
//ORCA_API HRESULT FS_GetImageSize(lpcString_t, struct AXsize*);
ORCA_API lpcString_t FS_ParseArgs(LPSTR s, reqArg_t *args, size_t maxargs);

/* Reconstruct the space-separated CSS class string for an object.
 * Writes up to len bytes into buf and returns buf, or NULL if the object
 * has no StyleController or no classes are set. */
ORCA_API lpcString_t
OBJ_GetRawStyleClasses(struct Object *object, LPSTR buf, uint32_t len);

// Editor stuff
ORCA_API void FS_InitHash(void);
ORCA_API void FS_ShutdownHash(void);

/*
 Network operations
 */

typedef void (*SERVICEREADPROC)(struct network_service*);

// bool_t net_socket_has_data(int sockfd);
// int  net_open_socket(int port);
// void net_close_socket(int net_socket);
// int  net_accept(int net_socket);
// int  net_connect(lpcString_t  addr, int port);
// int  net_packet(int net_socket, struct AXbuffer* net_message);
// int  net_send_packet(int net_socket, struct AXbuffer* net_message);
// int  net_set_nonblocking(int sockfd);
// bool_t net_has_no_error(void);

struct network_service* ConnectService(lpcString_t, uint16_t, SERVICEREADPROC);
void ReleaseService(struct network_service*);

HRESULT StartService(struct network_service*, SERVICEREADPROC);
HRESULT StopService(struct network_service*);
void _ServiceRead(struct network_service*);

// void Net_Init(void);
// void Net_Shutdown(void);

/*
 Console functions
 */

ORCA_API void Con_Init(void);
ORCA_API void Con_Shutdown(void);

/*
 VM stuff
 */

#ifdef USE_VM

typedef struct VM* PVM;
typedef struct _VMDEBUG* PVMDEBUG;

typedef uint32_t (*VM_SysCall)(PVM, uint32_t);

#define VM_STACK_SIZE 64 * 1024
#define VM_HEAP_SIZE 16 * 1024 * 1024

#define ID_ORCA 0x4143524F

typedef struct _VMPROGRAM
{
  uint32_t magic;
  uint32_t progsize;
  uint32_t num_symbols;
  byte_t data[];
}* PVMPROGRAM;

void
vm_execute(PVM vm, lpcString_t symbol);
PVM
vm_create(VM_SysCall systemCalls,
          uint32_t stack_size,
          uint32_t heap_size,
          PVMPROGRAM program);
void
vm_attach_debug(PVM vm, PVMDEBUG debugs, uint32_t numdebugs);
void vm_shutdown(PVM);
// Function to initialize the memory manager
void
initialize_memory_manager(PVM vm, void* buffer, size_t buffer_size);

void*
vm_allocmem(PVM vm, size_t size);
void*
vm_reallocmem(PVM vm, void* ptr, size_t size);
void
vm_freemem(PVM vm, void* ptr);

PVM
VM_Init(void);

#endif

typedef enum
{
  LOC_UNDEFINED,
  LOC_RESOURCE,
  LOC_TEXT,
} LOCALE_TYPE;

ORCA_API lpcString_t
Loc_GetString(lpcString_t, LOCALE_TYPE);


ORCA_API struct token*
Token_Create(lpcString_t szSourceCode);

ORCA_API void
Token_Release(struct token* pToken);

//struct IFileSystem {
//  void* (*LoadBundle)(const char* path);
//  bool_t (*HasChangedFiles)(void*);
//  bool_t (*FileExists)(const char* path);
//  bool_t (*OpenFile)(const char* path);
//};

#endif
