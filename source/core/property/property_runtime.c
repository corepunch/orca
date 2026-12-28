#include <source/core/core_local.h>

extern struct Object *FS_LoadObject(lpcString_t path);
extern lpcString_t FS_GetThemeValue(lpcString_t key);

static struct Property *s_binding_target;
static uint64_t s_binding_generation = 1;

uint64_t PROP_BindingGeneration(void) { return s_binding_generation; }
static int s_binding_suspended;

void PROP_InvalidateBindingPaths(void) { if (!s_binding_suspended) ++s_binding_generation; }
void PROP_SuspendBindingInvalidation(bool_t suspend) { s_binding_suspended += suspend ? 1 : -1; }

#define tok_op(name)                                                           \
  bool_t op_##name(struct token* token,                                        \
                   struct vm_register* regs,                                   \
                   struct Object *object,                                      \
                   struct vm_register* output)

#define MAX_PROG_REGS 16
#define evaluate op_evaluate

static bool_t
show_error(void)
{
  return FALSE;
}

bool_t
op_evaluate(struct token*,
            struct vm_register*,
            struct Object *,
            struct vm_register*);

/* --------------------------------------------------------------------------
 * Evaluation scratch and circular result pool for VM register strings.
 *
 * String-typed vm_registers store a (const char *) pointer into this pool
 * rather than inline bytes. Live operands must not be overwritten when a
 * complex expression exceeds the fixed scratch buffer. Overflow slabs stay
 * pinned across nested binding evaluations and are freed at the outer return.
 * The result pool preserves the existing bounded register-result lifetime;
 * properties import their own copies before subsequent evaluations reuse it.
 * -------------------------------------------------------------------------- */
#define VM_STRPOOL_SIZE 0x10000
static char     s_strpool[VM_STRPOOL_SIZE];
static uint32_t s_strpool_head = 0;
static char s_evalpool[VM_STRPOOL_SIZE];
static size_t s_evalpool_head;
static unsigned s_eval_depth;
static bool_t s_eval_failed;
static struct vm_string_slab {
  struct vm_string_slab *next;
  size_t used;
  char data[VM_STRPOOL_SIZE];
} *s_eval_slabs;

static const char *
vm_strtmp(const char *str)
{
  if (!str) str = "";
  /* Clamp to leave room for the null terminator without reading past str. */
  size_t len = strlen(str);
  if (len >= VM_STRPOOL_SIZE) len = VM_STRPOOL_SIZE - 1;
  size_t total = len + 1;
  if (s_eval_depth) {
    char *dest;
    if (s_evalpool_head + total <= sizeof(s_evalpool)) {
      dest = s_evalpool + s_evalpool_head;
      s_evalpool_head += total;
    } else {
      if (!s_eval_slabs || s_eval_slabs->used + total > VM_STRPOOL_SIZE) {
        struct vm_string_slab *slab = malloc(sizeof(*slab));
        if (!slab) { s_eval_failed = TRUE; return ""; }
        slab->next = s_eval_slabs;
        slab->used = 0;
        s_eval_slabs = slab;
      }
      dest = s_eval_slabs->data + s_eval_slabs->used;
      s_eval_slabs->used += total;
    }
    memcpy(dest, str, len);
    dest[len] = 0;
    return dest;
  }
  if (s_strpool_head + total > VM_STRPOOL_SIZE) {
    s_strpool_head = 0;   /* wrap around */
  }
  char *dest = s_strpool + s_strpool_head;
  memmove(dest, str, len);
  dest[len] = '\0';
  s_strpool_head += (uint32_t)total;
  return dest;
}

/* Store / retrieve a const char * in the float[] value array. */
#define VM_REG_SET_STR(r, s) \
  do { const char *_p = (s); memcpy((r)->value, &_p, sizeof(_p)); } while (0)
#define VM_REG_STR(r)  (*(const char *const *)(r)->value)

static eDataType_t
InitOutput(struct vm_register* output, eDataType_t type, uint32_t size)
{
  switch (type) {
    case kDataTypeStruct:
    case kDataTypeColor:
      output->type = kDataTypeFloat;
      break;
    default:
      output->type = type;
      break;
  }
//  output->type = type;
  output->size = size;
  return type;
}

static bool_t
getargint(struct vm_register* r)
{
  bool_t integer = TRUE;
  FOR_LOOP(j, TOKEN_MAX_ARGS)
  {
    integer &= !r[j].type || r[j].type < kDataTypeFloat;
  }
  return integer;
}

static void
getargtype(struct vm_register* r, struct vm_register* o)
{
  FOR_LOOP(j, TOKEN_MAX_ARGS)
  {
    o->type = MAX(o->type, r[j].type);
    o->size = MAX(o->size, r[j].size);
  }
  if (o->type == kDataTypeFloat) {
    o->type = (getargint(r) ? kDataTypeInt : kDataTypeFloat);
  }
}

static xmlNodePtr
findnode(xmlNodePtr node, xmlChar const* lookup)
{
  xmlForEach(child, node)
  {
    WITH(xmlChar, name, xmlGetProp(child, XMLSTR("name")), xmlFree)
    {
      if (!xmlStrcmp(name, lookup)) {
        xmlFree(name);
        return child;
      }
    }
  }
  return NULL;
}

static xmlNodePtr
navigatenode(xmlNodePtr data, xmlChar const* sep)
{
  while (data && sep++) {
    xmlChar const* next = xmlStrchr(sep, '/');
    size_t len = next ? (size_t)(next - sep) : xmlStrlen(sep);
    xmlChar name[sizeof(shortStr_t)] = { 0 };
    memcpy(name, sep, MIN(len, sizeof(name) - 1));
    if (!(data = findnode(data, name)))
      return NULL;
    sep = next;
    next = next ? xmlStrchr(++next, '/') : NULL;
  }
  return data;
}

static xmlNodePtr
getservice(struct Object *hobj, lpcString_t name)
{
#if SERVICE_ENABLED
  (void)name;
  Con_Error("SERVICE_ENABLED requires an explicit Lua state provider");
#else
  (void)name;
#endif
  (void)hobj;
  return NULL;
}

static struct Object *
_BindingTemplateOrRoot(struct Object *object)
{
  struct Object *root = object;
  for (struct Object *it = object; it; it = OBJ_GetParent(it)) {
    if (OBJ_GetFlags(it) & OF_TEMPLATE) {
      return it;
    }
    root = it;
  }
  return root;
}

/* A call needs an argument; kDataTypeBool is 0, so test the argument itself
   rather than its register type, or AND/OR/IF over booleans never dispatch. */
#define CALL(NAME) \
if (!strcmp(token->text, #NAME) && token->args[0]) \
return (token->cache.func=op_##NAME)(token, t, object, output);

#define CALL_XYZ(NAME, FUNC, COMP) \
if (!strcmp(token->text, #NAME) && token->args[0]) {\
token->cache.component = COMP; \
return (token->cache.func=op_##FUNC)(token, t, object, output); \
}

#define OPERATOR(NAME, OPER) \
tok_op(NAME) { \
  getargtype(regs, output); \
  FOR_LOOP(i, output->size / sizeof(float)) \
{ \
  float v[TOKEN_MAX_ARGS]; \
  FOR_LOOP(j, TOKEN_MAX_ARGS) \
  { \
    v[j] = regs[j].value[regs[j].type == kDataTypeFloat ? 0 : i]; \
  } \
    output->value[i] = output->type == kDataTypeInt ? roundf(OPER) : (OPER); \
  } \
  return TRUE; \
}

tok_op(identifier)
{
  memcpy(output, &regs[token->reg], sizeof(*output));
  return TRUE;
}

tok_op(assign)
{
  assert(token->args[0] && token->args[1]);
  if (!evaluate(token->args[1], regs, object, output)) {
    return show_error();
  }
  memcpy(&regs[token->args[0]->reg], output, sizeof(*output));
  return TRUE;
}

/* A concatenation side as text: strings as they are, numbers in %g. */
static lpcString_t
vm_text(struct vm_register *reg, char *buf, size_t size)
{
  if (reg->type == kDataTypeString) return VM_REG_STR(reg) ? VM_REG_STR(reg) : "";
  snprintf(buf, size, "%g", reg->value[0]);
  return buf;
}
tok_op(CONCAT) {
  char tmp[MAX_PROPERTY_STRING], left[32], right[32];
  snprintf(tmp, sizeof(tmp), "%s%s", vm_text(&regs[0], left, sizeof(left)),
           vm_text(&regs[1], right, sizeof(right)));
  InitOutput(output, kDataTypeString, sizeof(const char *));
  VM_REG_SET_STR(output, vm_strtmp(tmp));
  return TRUE;
}
tok_op(STRING) {
  char tmp[MAX_PROPERTY_STRING];
  InitOutput(output, kDataTypeString, sizeof(const char *));
  switch (regs->type) {
    case kDataTypeBool:
    case kDataTypeFloat:
    case kDataTypeInt:
      snprintf(tmp, sizeof(tmp), "%g", regs->value[0]);
      VM_REG_SET_STR(output, vm_strtmp(tmp));
      return TRUE;
    case kDataTypeString:
      VM_REG_SET_STR(output, VM_REG_STR(regs));  /* pointer copy — no re-allocation */
      return TRUE;
    default:
      assert(0);
      return FALSE;
  }
}
tok_op(FLOAT) {
  InitOutput(output, kDataTypeFloat, sizeof(float));
  switch (regs->type) {
    case kDataTypeBool:
    case kDataTypeFloat:
    case kDataTypeInt:
      output->value[0] = regs->value[0];
      return TRUE;
    case kDataTypeString:
      output->value[0] = (float)atof(VM_REG_STR(regs));
      return TRUE;
    default:
      assert(0);
      return FALSE;
  }
}
tok_op(INT) {
  InitOutput(output, kDataTypeInt, sizeof(uint32_t));
  switch (regs->type) {
    case kDataTypeBool:
    case kDataTypeFloat:
    case kDataTypeInt:
      output->value[0] = round(regs->value[0]);
      return TRUE;
    case kDataTypeString:
      output->value[0] = (float)atoi(VM_REG_STR(regs));
      return TRUE;
    default:
      assert(0);
      return FALSE;
  }
}
tok_op(CREATEROTATION_XYZ) {
  if (regs->type < kDataTypeString) {
    memset(output->value, 0, sizeof(output->value));
    InitOutput(output, kDataTypeFloat, sizeof(struct vec3));
    output->value[token->cache.component] = regs->value[0];
    return TRUE;
  } else {
    return FALSE;
  }
}
static inline bool_t DATA_IsVector(eDataType_t type) {
  return type == kDataTypeFloat || type == kDataTypeStruct || type == kDataTypeColor;
}
tok_op(EXTRACT_XYZ) {
  if (DATA_IsVector(regs->type) &&
      regs->size >= sizeof(float) * (uint32_t)(token->cache.component + 1)) {
    InitOutput(output, kDataTypeFloat, sizeof(float));
    output->value[0] = regs->value[token->cache.component];
    return TRUE;
  } else {
    return FALSE;
  }
}
tok_op(MAKE_VECTOR) {
  InitOutput(output, kDataTypeFloat, sizeof(float) * token->cache.component);
  FOR_LOOP(i, token->cache.component) {
    if (regs[i].type >= kDataTypeString) {
      return FALSE;
    } else {
      output->value[i] = regs[i].value[0];
    }
  }
  return TRUE;
}
tok_op(COLOR4) {
  if (regs[0].type < kDataTypeString &&
      regs[1].type < kDataTypeString &&
      regs[2].type < kDataTypeString &&
      regs[3].type < kDataTypeString)
  {
    InitOutput(output, kDataTypeFloat, sizeof(struct color));
    output->value[0] = regs[0].value[0];
    output->value[1] = regs[1].value[0];
    output->value[2] = regs[2].value[0];
    output->value[3] = regs[3].value[0];
    return TRUE;
  } else {
    return FALSE;
  }
}
tok_op(ANIMATE) {
  return FALSE;
}

OPERATOR(ADD, v[0] + v[1]);
/* "+" joins text when either side holds a string and adds numbers otherwise.
   It decides on every evaluation: a path that resolves only after the first
   run (a record presented later) must not keep the first run's choice. */
tok_op(PLUS) {
  bool_t text = regs[0].type == kDataTypeString || regs[1].type == kDataTypeString;
  return (text ? op_CONCAT : op_ADD)(token, regs, object, output);
}
OPERATOR(MUL, v[0] * v[1]);
OPERATOR(SUB, v[0] - v[1]);
OPERATOR(DIV, v[0] / v[1]);
OPERATOR(EQUAL_NUMBER, fabs(v[0] - v[1]) < 0.0001f);
tok_op(EQUAL) {
  bool_t left = regs[0].type == kDataTypeString;
  bool_t right = regs[1].type == kDataTypeString;
  if (!left && !right) return op_EQUAL_NUMBER(token, regs, object, output);
  const char *a = VM_REG_STR(&regs[0]), *b = VM_REG_STR(&regs[1]);
  InitOutput(output, kDataTypeInt, sizeof(float));
  output->value[0] = left && right && !strcmp(a ? a : "", b ? b : "");
  return TRUE;
}
OPERATOR(UNM, -v[0]);
OPERATOR(STEP, v[0] <= v[1]);
OPERATOR(CLAMP, fmax(v[0], fmin(v[1], v[2])));
OPERATOR(LINEARSTEP, fmax(0, fmin(1, (v[2] - v[0]) / (v[1] - v[0]))));
OPERATOR(MIX, (v[1] - v[0]) * v[2] + v[0]);
OPERATOR(SCALE, fmax(0, fmin(1, (v[2] - v[0]) / (v[1] - v[0]))));
OPERATOR(BOOL_NUMBER, v[0] != 0 ? 1 : 0);
/* A string is true when it is non-empty, as in IF. The generic operator would
   type the result as a string and write a float into its pointer. */
tok_op(BOOL) {
  if (regs[0].type != kDataTypeString) return op_BOOL_NUMBER(token, regs, object, output);
  const char *s = VM_REG_STR(&regs[0]);
  InitOutput(output, kDataTypeInt, sizeof(float));
  output->value[0] = s && *s ? 1 : 0;
  return TRUE;
}
/* NOT inverts a flag, a number or a string's truth as IF reads it. Like BOOL
   it yields an integer, so it binds straight to a boolean property such as
   Node.Visible; NOT(STEP(900, {Screen.Width})) is true below 900 points. */
tok_op(NOT) {
  bool_t on;
  if (regs[0].type == kDataTypeString) {
    const char *s = VM_REG_STR(&regs[0]);
    on = s && *s;
  } else {
    on = regs[0].value[0] != 0.0f;
  }
  InitOutput(output, kDataTypeInt, sizeof(float));
  output->value[0] = on ? 0 : 1;
  return TRUE;
}
OPERATOR(AND, v[0] != 0 && v[1] != 0);
OPERATOR(OR, v[0] != 0 || v[1] != 0);
OPERATOR(ABS, fabs(v[0]));
OPERATOR(CEIL, ceilf(v[0]));
OPERATOR(FLOOR, floorf(v[0]));
OPERATOR(ROUND, roundf(v[0]));
OPERATOR(SQRT, sqrtf(v[0]));
OPERATOR(MAX, fmax(v[0], v[1]));
OPERATOR(MIN, fmin(v[0], v[1]));
OPERATOR(MOD, fmodf(v[0], v[1]));
OPERATOR(REM, fmodf(v[0], v[1]));
OPERATOR(POW, powf(v[0], v[1]));

tok_op(IF) {
  /* regs[0] = condition, regs[1] = true-value, regs[2] = false-value */
  bool_t cond;
  if (regs[0].type == kDataTypeString) {
    const char *s = VM_REG_STR(&regs[0]);
    cond = s && *s != '\0';
  } else {
    cond = regs[0].value[0] != 0.0f;
  }
  struct vm_register *result = cond ? &regs[1] : &regs[2];
  memcpy(output, result, sizeof(*output));
  return TRUE;
}

tok_op(call)
{
  struct vm_register t[TOKEN_MAX_ARGS] = { 0 };
  FOR_LOOP(j, TOKEN_MAX_ARGS)
  {
    if (token->args[j] && !evaluate(token->args[j], regs, object, t + j)) {
      return show_error();
    }
  }
  if (token->cache.func) {
    return token->cache.func(token, t, object, output);
  }
  
  if (!strcmp(token->text, "ADD") && token->args[0])
    return (token->cache.func=op_PLUS)(token, t, object, output);
  CALL(MUL);
  CALL(SUB);
  CALL(DIV);
  CALL(EQUAL);
  CALL(UNM);
  CALL(STEP);
  CALL(CLAMP);
  CALL(LINEARSTEP);
  CALL(MIX);
  CALL(SCALE);
  CALL(BOOL);
  CALL(NOT);
  CALL(AND);
  CALL(OR);
  CALL(ABS);
  CALL(CEIL);
  CALL(FLOOR);
  CALL(ROUND);
  CALL(SQRT);
  CALL(MAX);
  CALL(MIN);
  CALL(MOD);
  CALL(REM);
  CALL(POW);
  CALL(IF);
  CALL(STRING);
  CALL(FLOAT);
  CALL(INT);
  CALL(COLOR4);
  CALL(ANIMATE);
  CALL_XYZ(VECTOR2, MAKE_VECTOR, 2);
  CALL_XYZ(VECTOR3, MAKE_VECTOR, 3);
  CALL_XYZ(VECTOR4, MAKE_VECTOR, 4);
  CALL_XYZ(CREATEROTATION, MAKE_VECTOR, 3);
  CALL_XYZ(CREATEROTATIONX, CREATEROTATION_XYZ, 0);
  CALL_XYZ(CREATEROTATIONY, CREATEROTATION_XYZ, 1);
  CALL_XYZ(CREATEROTATIONZ, CREATEROTATION_XYZ, 2);
  CALL_XYZ(VECTOR3X, EXTRACT_XYZ, 0);
  CALL_XYZ(VECTOR3Y, EXTRACT_XYZ, 1);
  CALL_XYZ(VECTOR3Z, EXTRACT_XYZ, 2);
  CALL_XYZ(COLORR, EXTRACT_XYZ, 0);
  CALL_XYZ(COLORG, EXTRACT_XYZ, 1);
  CALL_XYZ(COLORB, EXTRACT_XYZ, 2);
  CALL_XYZ(COLORA, EXTRACT_XYZ, 3);
  CALL_XYZ(EXTRACTEULERX, EXTRACT_XYZ, 0);
  CALL_XYZ(EXTRACTEULERY, EXTRACT_XYZ, 1);
  CALL_XYZ(EXTRACTEULERZ, EXTRACT_XYZ, 2);

  /* A typo in an authored or edited binding must not abort the process. */
  Con_Error("Unsupported operation %s\n", token->text);

  return show_error();
}

LPSTR
ftostr(LPSTR buffer, size_t buffer_size, float value)
{
  // Use snprintf to safely format the float into the buffer with %g.
  int written = snprintf(buffer, buffer_size, "%g", value);
  // If the value was written successfully, return the end of the string.
  if (written > 0 && (size_t)written < buffer_size) {
    return buffer + written;
  }
  // If there was an error or the buffer was too small, return NULL.
  return NULL;
}

static void set_string(struct Property *prop, char const* str) {
  char** value = (char**)PROP_GetValue(prop);
  if (!*value || strcmp(*value, str)) {
    PROP_SetValue(prop, &str);
  }
}

static bool_t
PrintToProperty(struct Property *prop, struct vm_register* r)
{
  char dest[MAX_PROPERTY_STRING];
  switch (r->type) {
    case kDataTypeBool:
    case kDataTypeInt:
      snprintf(dest, MAX_PROPERTY_STRING, "%.0g", r->value[0]);
      set_string(prop, dest);
      return TRUE;
    case kDataTypeFloat:
      snprintf(dest, MAX_PROPERTY_STRING, "%g", r->value[0]);
      set_string(prop, dest);
      return TRUE;
    case kDataTypeString:
      set_string(prop, VM_REG_STR(r));
      return TRUE;
    default:
      return show_error();
  }
}

bool_t
PROP_Import(struct Property *prop,
            struct vm_register* r)
{
  switch (PROP_GetType(prop)) {
    case kDataTypeString:
      return PrintToProperty(prop, r);

    case kDataTypeEnum:
      if (r->type == kDataTypeString) {
        lpcString_t const* enum_values = PROP_GetDesc(prop)->EnumValues;
        int idx = 0;
        while (enum_values && enum_values[idx] && strcasecmp(enum_values[idx], VM_REG_STR(r)) != 0)
          idx++;
        PROP_SetValue(prop, &idx);
        return TRUE;
      }
      break;

    case kDataTypeBool:
      switch (r->type) {
        case kDataTypeFloat:
          PROP_SetValue(prop, &(float){ *r->value > 0 });
          return TRUE;
        case kDataTypeInt:
        case kDataTypeBool:
        case kDataTypeEnum:
          PROP_SetValue(prop, &(int){ *r->value > 0 });
          return TRUE;
        case kDataTypeString: {
          const char *boolstr = *r->value > 0 ? "true" : "false";
          PROP_SetValue(prop, &boolstr);
          return TRUE;
        }
        default:
          return FALSE;
      }

    case kDataTypeInt:
      switch (r->type) {
        case kDataTypeInt:
        case kDataTypeBool:
        case kDataTypeEnum:
        case kDataTypeFloat:
          PROP_SetValue(prop, &(int){ *r->value });
          return TRUE;
        default:
          return FALSE;
      }

    case kDataTypeFloat:
      switch (r->type) {
        case kDataTypeString:
          assert(PROP_GetSize(prop) == sizeof(float));
          PROP_SetValue(prop, &(float){ (float)atof(VM_REG_STR(r)) });
          return TRUE;
        case kDataTypeInt:
        case kDataTypeBool:
        case kDataTypeEnum:
          PROP_SetValue(prop, &(float){ *r->value });
          return TRUE;
        case kDataTypeFloat:
          PROP_SetValue(prop, r->value);
          return TRUE;
        default:
          return FALSE;
      }

    case kDataTypeColor:
      if (DATA_IsVector(r->type)) {
        PROP_SetValue(prop, r->value);
        return TRUE;
      }
      if (PROP_GetSize(prop) == r->size) {
        PROP_SetValue(prop, r->value);
        return TRUE;
      }
      if (r->type == kDataTypeString) {
        lpcString_t value = VM_REG_STR(r);
        value = value[0] == '$' ? FS_GetThemeValue(value) : value;
        if (!value) return FALSE;
        struct color clr = COLOR_Parse(value);
        PROP_SetValue(prop, &clr);
        return TRUE;
      }
      Con_Error("Binding import failed: cannot assign register type %d (size %u) to property %s of type %d (size %u)",
                r->type,
                r->size,
                PROP_GetName(prop),
                PROP_GetType(prop),
                PROP_GetSize(prop));
      return FALSE;

    case kDataTypeStruct:
      if (DATA_IsVector(r->type)) {
        PROP_SetValue(prop, r->value);
        return TRUE;
      }
      if (PROP_GetSize(prop) == r->size) {
        PROP_SetValue(prop, r->value);
        return TRUE;
      }
      Con_Error("Binding import failed: cannot assign register type %d (size %u) to property %s of type %d (size %u)",
                r->type,
                r->size,
                PROP_GetName(prop),
                PROP_GetType(prop),
                PROP_GetSize(prop));
      return FALSE;

    case kDataTypeObject:
      if (r->type == kDataTypeString) {
        lpcString_t path = VM_REG_STR(r);
        if (!path || !*path) {
          PROP_SetValue(prop, &(struct Object *){ NULL });
          return TRUE;
        }
        struct Object *current = PROP_GetObjectValue(prop);
        lpcString_t current_path = current ? OBJ_GetSourceFile(current) : NULL;
        if (current_path && !strcmp(current_path, path)) return TRUE;
        struct Object *loaded = FS_LoadObject(path);
        if (!loaded) return FALSE;
        PROP_SetValue(prop, &loaded);
        OBJ_ReleaseRef(loaded);
        return TRUE;
      }
      if (PROP_GetSize(prop) == r->size) {
        PROP_SetValue(prop, r->value);
        return TRUE;
      }
      Con_Error("Binding import failed: cannot assign register type %d to property %s of type %d",
                r->type,
                PROP_GetName(prop),
                PROP_GetType(prop));
      return FALSE;

    default:
      if (r->type != PROP_GetType(prop)) {
        Con_Error("Binding import failed: cannot assign register type %d to property %s of type %d",
                  r->type,
                  PROP_GetName(prop),
                  PROP_GetType(prop));
        return FALSE;
      }
      PROP_SetValue(prop, r->value);
      return TRUE;
  }
  return FALSE;
}

static bool_t
PROP_Export(struct Property *prop,
            struct vm_register* r)
{
  PROP_Update(prop);
  void const *value = PROP_GetValue(prop);
  switch (InitOutput(r, PROP_GetType(prop), PROP_GetSize(prop))) {
    case kDataTypeInt:
    case kDataTypeBool:
      *r->value = value ? *(int*)value : 0;
      return TRUE;
    case kDataTypeString: {
      lpcString_t *str = (lpcString_t*)value;
      InitOutput(r, kDataTypeString, sizeof(const char *));
      VM_REG_SET_STR(r, vm_strtmp(str ? *str : NULL));
      return TRUE;
    }
    default:
      if (value) {
        memcpy(r->value, value, PROP_GetSize(prop));
      } else {
        memset(r->value, 0, PROP_GetSize(prop));
      }
      return TRUE;
  }
}

static bool_t
_BindingPropertyHasEffectiveValue(struct Property *prop)
{
  if (!prop) {
    return FALSE;
  }
  if (!PROP_IsNull(prop)) {
    return TRUE;
  }
  return PROP_GetDesc(prop) && PROP_GetDesc(prop)->IsInherited && PROP_GetValue(prop) != NULL;
}

#include <UIKit/UIKit.h> // for GetNode/GetScreen

static struct Object *
BindingContextStart(struct Object *object)
{
  // A DataContext binding reads its inherited context, not its previous result.
  if (s_binding_target && PROP_GetObject(s_binding_target) == object &&
      !strcmp(PROP_GetDesc(s_binding_target)->Name, "DataContext")) return OBJ_GetParent(object);
  return object;
}

static struct Object *
_FindDataContextObject(struct Object *object, void **component)
{
  struct Node *node = GetNode(object);
  if (node && node->DataContext) {
    if (component) {
      *component = node->DataContext;
    }
    return CMP_GetObject(node->DataContext);
  }

  struct Screen *screen = GetScreen(object);
  if (screen && screen->DataContext) {
    if (component) {
      *component = screen->DataContext;
    }
    return CMP_GetObject(screen->DataContext);
  }

  return NULL;
}

/* Shared cold path for reads and writes after graph invalidation. */
static struct Property *
ResolveArgumentPropertyUncached(struct Object *object, struct token *token, struct Object **dataRoot)
{
  char const *path = token->text;
  if (dataRoot) *dataRoot = NULL;
  if (!strncmp(path, "DataContext/", 12)) {
    for (struct Object *it = BindingContextStart(object); it; it = OBJ_GetParent(it)) {
      struct Object *context = _FindDataContextObject(it, NULL);
      if (!context) continue;
      char contextPath[MAX_PROPERTY_STRING] = {0};
      char const *name = strrchr(path + 12, '/');
      if (name) {
        size_t length = (size_t)(name - (path + 12));
        if (length >= sizeof(contextPath)) return NULL;
        memcpy(contextPath, path + 12, length);
        name++;
      } else name = path + 12;
      struct DataObject *data = (struct DataObject *)_SendMessage(
          context, DataContext, GetData, .Path = contextPath);
      struct Object *root = data ? CMP_GetObject(data) : NULL;
      if (dataRoot) *dataRoot = root;
      return root ? OBJ_FindPropertyByPath(root, name) : NULL;
    }
    return NULL;
  }
  if (*path == '.') return OBJ_FindPropertyByPath(object, path);
  if (*path == '#') {
    char const *separator = strchr(path, '/');
    if (!separator) return NULL;
    if (!strncmp(path, "##Root/", 7))
      return token->rootnode ? OBJ_FindPropertyByPath(token->rootnode, separator + 1) : NULL;
    if (!strncmp(path, "##Template/", 11)) {
      for (struct Object *it = OBJ_GetParent(object); it; it = OBJ_GetParent(it))
        if (OBJ_GetFlags(it) & OF_TEMPLATE) return OBJ_FindPropertyByPath(it, separator + 1);
      return NULL;
    }
    struct Object *child = OBJ_FindChildByAlias(object, fnv1a32_range(path + 1, separator));
    return child ? OBJ_FindPropertyByPath(child, separator + 1) : NULL;
  }
  struct Object *scope = _BindingTemplateOrRoot(object);
  struct Property *property = OBJ_FindPropertyByPath(object, path);
  if (scope && scope != object && (!property || !_BindingPropertyHasEffectiveValue(property))) {
    struct Property *scoped = OBJ_FindPropertyByPath(scope, path);
    if (scoped && (_BindingPropertyHasEffectiveValue(scoped) || !property)) property = scoped;
  }
  return property;
}

static struct Property *
ResolveArgumentProperty(struct Object *object, struct token *token, struct Object **dataRoot)
{
  const char *path = token->text;
  /* Bare names can switch between the local and template scopes when scalar
     values become effective. Keep that fallback dynamic. */
  const char *leaf = path;
  if (!strncmp(path, "DataContext/", 12)) leaf = path + 12;
  else if (*path == '.') {
    while (!strncmp(leaf, "../", 3) || !strncmp(leaf, "./", 2))
      leaf += leaf[1] == '.' ? 3 : 2;
  } else leaf = NULL;
  /* Object-valued intermediate bindings must still be evaluated each read.
     Cache only a leaf after an inherited context or parent chain. Aliases
     stay dynamic because ResourceDictionary entries may be edited in place. */
  bool_t cacheable = leaf && !strchr(leaf, '/');
  if (!cacheable) return ResolveArgumentPropertyUncached(object, token, dataRoot);
  if (token->pathGeneration == s_binding_generation && token->pathOwner == object) {
    if (dataRoot) *dataRoot = token->pathDataRoot;
    return token->pathProperty;
  }
  struct Object *root = NULL;
  struct Property *property = ResolveArgumentPropertyUncached(object, token, &root);
  token->pathOwner = object;
  token->pathDataRoot = root;
  token->pathProperty = property;
  /* Resolution may lazily create properties, so capture the generation last. */
  token->pathGeneration = s_binding_generation;
  if (dataRoot) *dataRoot = root;
  return property;
}

struct Property *
PROP_ResolveBindingSource(struct Object *object, struct token *token)
{
  if (!token || token->type != tok_argument || token->next ||
      !strcmp(token->text, "DataContext") || strstr(token->text, "Service/")) return NULL;
  return ResolveArgumentProperty(object, token, NULL);
}

tok_op(argument)
{
  struct Property *p = NULL;
  int isDataContextPath = 0;
  // Borrowed resolved paths are guarded by graph and property lifetime invalidation.
  if (*token->text == '#' || *token->text == '.' || !strncmp(token->text, "DataContext/", 12)) {
    struct Object *dataRoot = NULL;
    isDataContextPath = !strncmp(token->text, "DataContext/", 12);
    p = ResolveArgumentProperty(object, token, &dataRoot);
    if (isDataContextPath && !p) {
      const char *name = strrchr(token->text, '/');
      struct Object *child = dataRoot && name ? OBJ_FindByPath(dataRoot, name + 1) : NULL;
      if (child) {
        InitOutput(output, kDataTypeObject, sizeof(child));
        memcpy(output->value, &child, sizeof(child));
        return TRUE;
      }
      if (dataRoot && name && (!strcmp(name + 1, "Name") || !strcmp(name + 1, "id"))) {
        InitOutput(output, kDataTypeString, sizeof(const char *));
        VM_REG_SET_STR(output, vm_strtmp(OBJ_GetName(dataRoot)));
        return TRUE;
      }
      memset(output, 0, sizeof(*output));
      if (s_binding_target && PROP_GetType(s_binding_target) == kDataTypeObject) {
        InitOutput(output, kDataTypeObject, sizeof(struct Object *));
        return TRUE;
      }
      InitOutput(output, kDataTypeFloat, sizeof(float));
      return TRUE;
    }
  } else if (!strcmp(token->text, "DataContext")) {
    for (struct Object *it = BindingContextStart(object); it; it = OBJ_GetParent(it)) {
      struct Object *context = _FindDataContextObject(it, NULL);
      if (context) {
        struct DataObject *data = (struct DataObject *)_SendMessage(context, DataContext, GetData, .Path = "");
        struct Object *root = data ? CMP_GetObject(data) : context;
        memcpy(output->value, &root, sizeof(root));
        InitOutput(output, kDataTypeObject, sizeof(handle_t));
        return TRUE;
      }
    }
    memset(output, 0, sizeof(*output));
    InitOutput(output, kDataTypeObject, sizeof(struct Object *));
    return TRUE;
  } else if (strstr(token->text, "Service/")) {
    shortStr_t name = { 0 };
    lpcString_t sep = strchr(token->text, '/');
    strncpy(name, token->text, MIN(sep - token->text, sizeof(name)));
    xmlNodePtr data = navigatenode(getservice(object, name), BAD_CAST sep);
    if (data) {
#define BIND_INT_XML(TYPE)                                                     \
  case type_##TYPE:                                                            \
    output->size = sizeof(TYPE##_t);                                           \
    output->value[0] = *(TYPE##_t*)&data->_private;                            \
    output->type = kDataTypeInt;                                                      \
    return TRUE;

      switch (data->extra) {
        case type_bool:
          output->size = 1;
          output->value[0] = *(LPSTR)&data->_private;
          output->type = kDataTypeBool;
          return TRUE;
          BIND_INT_XML(int8)
          BIND_INT_XML(uint8)
          BIND_INT_XML(int16)
          BIND_INT_XML(uint16)
          BIND_INT_XML(int32)
          BIND_INT_XML(uint32)
          BIND_INT_XML(int64)
          BIND_INT_XML(uint64)
        default:
          Con_Error("Unknwon type %d in XML binding", data->extra);
          break;
      }
    }
  } else {
    p = ResolveArgumentProperty(object, token, NULL);
  }
  if (p) {
    return PROP_Export(p, output);
  } else {
    Con_Error("Can't find property \"%s\"", token->text);
    memset(output, 0, sizeof(*output));
    return show_error();
  }
}
tok_op(constant)
{
  if (strchr(token->text, '.')) {
    InitOutput(output, kDataTypeFloat, sizeof(float));
  } else {
    InitOutput(output, kDataTypeInt, sizeof(uint32_t));
  }
  *((float*)output->value) = atof(token->text);
  return TRUE;
}
tok_op(string)
{
  InitOutput(output, kDataTypeString, sizeof(const char *));
  VM_REG_SET_STR(output, vm_strtmp(token->text));
  return TRUE;
}

typedef bool_t (*op_t)(struct token*,
                       struct vm_register*,
                       struct Object *,
                       struct vm_register*);

static op_t ops[] = {
  op_identifier, op_assign, op_call, op_argument, op_constant, op_string,
};

bool_t
op_evaluate(struct token* token,
            struct vm_register* regs,
            struct Object *object,
            struct vm_register* output)
{
  if (!token)
    return show_error();
  assert(token->type < tok_count);
  memset(output, 0, sizeof(*output));
  return ops[token->type](token, regs, object, output);
}

bool_t
OBJ_RunProgram(struct Object *object,
               struct token* token,
               struct vm_register* output)
{
  struct vm_register vm[MAX_PROG_REGS];
  bool_t success = TRUE;
  if (!s_eval_depth++) {
    s_evalpool_head = 0;
    s_eval_failed = FALSE;
  }
  FOR_EACH_LIST(struct token, tok, token)
  {
    if (!op_evaluate(tok, vm, object, output)) {
      success = FALSE;
      break;
    }
  }
  success = success && !s_eval_failed;
  if (!--s_eval_depth) {
    if (success && output->type == kDataTypeString)
      VM_REG_SET_STR(output, vm_strtmp(VM_REG_STR(output)));
    while (s_eval_slabs) {
      struct vm_string_slab *slab = s_eval_slabs;
      s_eval_slabs = slab->next;
      free(slab);
    }
  }
  return success;
}

bool_t
PROP_RunBindingProgram(struct Property *property, struct token *token, struct vm_register *output)
{
  struct Property *previous = s_binding_target;
  s_binding_target = property;
  struct Object *context = PROP_GetObject(property);
  struct Trigger *trigger = GetTrigger(context);
  if (trigger && trigger->_host) context = trigger->_host;
  bool_t result = OBJ_RunProgram(context, token, output);
  s_binding_target = previous;
  return result;
}
