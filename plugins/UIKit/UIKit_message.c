#include <UIKit/UIKit.h>
#include <include/api.h>
#include <source/core/object/object_internal.h>
#include <source/core/property/property_internal.h>
#include "UIKit_message.h"
#include <include/orca_input.h>

#define DRAG_SESSION "__DRAG_SESSION__"
#define DRAG_THRESHOLD 4

static char scroll_capture_key, pinch_capture_key;

extern struct Property *
luaX_getobjectcallback(lua_State* L, struct Object *object, uint32_t id);

static void
push_object_message_arg(lua_State* L, struct AXmessage* msg, struct Property *handler)
{
  if (!msg->lParam) {
    lua_pushnil(L);
    return;
  }

  luaL_getmetatable(L, PROP_GetDesc(handler)->TypeString);
  lua_pushlightuserdata(L, msg->lParam);
  lua_call(L, 1, 1);
}

static LRESULT
_DispatchRoutedObjectMessage(void *context, struct Object *current, struct Object *target,
                             uint32_t message, wParam_t wparam, lParam_t lparam)
{
  lua_State *L = context;
  struct AXmessage event = { .target = target, .message = message, .wParam = wparam, .lParam = lparam };
  struct Property *handler = luaX_getobjectcallback(L, current, message);
  if (handler) {
    OBJ_DispatchTriggers(current, target, message, lparam);
    if ((message == ID_Timer_Tick || message == ID_Object_Timer) && lparam)
      OBJ_GuardTimerCallback(L, target, ((struct Object_TimerEventArgs *)lparam)->timerId);
    luaX_import(L, "orca", "async");
    lua_insert(L, -2);
    luaX_pushObject(L, current);
    push_object_message_arg(L, &event, handler);
    luaX_pushObject(L, target);
    if (lua_pcall(L, 4, 0, 0) != LUA_OK) {
      Con_Error("Message handler 0x%08x: %s", message, luaL_checkstring(L, -1));
      lua_pop(L, 1);
    }
    return TRUE;
  }
  return OBJ_SendMessageFrom(current, target, message, wparam, lparam);
}

bool_t
CORE_HandleObjectMessage(lua_State *L, struct AXmessage* msg)
{
  if (msg->message == ID_Object_LoadController && msg->target && msg->lParam) {
    struct Object_LoadControllerEventArgs *args = (void *)msg->lParam;
    if (args->Path && *args->Path)
      OBJ_LoadController(L, msg->target, args->Path);
    return TRUE;
  }

  if (msg->message == ID_Node_ViewDidLoad && msg->target &&
      !((struct Object *)msg->target)->controller_ref) {
    struct Property *cprop = OBJ_FindLongProperty(msg->target, ID_Node_Controller);
    if (cprop && PROP_GetType(cprop) == kDataTypeString) {
      const char *path = *(const char **)PROP_GetValue(cprop);
      OBJ_LoadController(L, msg->target, path);
    }
  }

  if (msg->message == ID_Object_BindHandler && msg->target && msg->lParam) {
    struct Object *target = msg->target;
    struct Object_BindHandlerEventArgs *args = (void *)msg->lParam;
    uint32_t prop_id = args->PropertyId;
    const char *func_name = args->FunctionName;
    struct Property *ep = OBJ_FindLongProperty(target, prop_id);
    if (msg->wParam == 1 && (!ep || !ep->handlerName || !func_name || strcmp(ep->handlerName, func_name)))
      return TRUE;
    if (!ep || PROP_GetType(ep) != kDataTypeEvent) return FALSE;
    if (msg->wParam != 1) {
      event_t *slot = (event_t *)PROP_GetValue(ep);
      if (*slot) luaL_unref(L, LUA_REGISTRYINDEX, *slot);
      *slot = 0;
      free(ep->handlerName);
      ep->handlerName = strdup(func_name ? func_name : "");
      ep->handlerOverride = FALSE;
    }
    bool_t handled = FALSE;
    if (func_name && *func_name) {
      // Walk up parents looking for a controller with this function.
      for (struct Object *hobj = target; hobj; hobj = OBJ_GetParent(hobj)) {
        if (!hobj->controller_ref) continue;
        lua_geti(L, LUA_REGISTRYINDEX, hobj->controller_ref);
        if (!lua_istable(L, -1)) { lua_pop(L, 1); continue; }
        lua_getfield(L, -1, func_name);
        if (lua_isfunction(L, -1)) {
          // Create closure: function(ctrl, fn) return fn(self, ...) end
          // Stack: ctrl_table, func
          lua_pushcclosure(L, _bind_handler_closure, 2);
          // Store closure in event property.
          struct Property *ep = OBJ_FindLongProperty(target, prop_id);
          if (ep && PROP_GetType(ep) == kDataTypeEvent) {
            event_t *slot = (event_t *)PROP_GetValue(ep);
            if (*slot) luaL_unref(L, LUA_REGISTRYINDEX, *slot);
            *slot = luaL_ref(L, LUA_REGISTRYINDEX);
          } else {
            lua_pop(L, 1); // closure not stored
          }
          handled = TRUE;
          break;
        }
        lua_pop(L, 2); // nil, table
      }
    }
    return handled;
  }

  enum MessageRouting route;
  if (axGetMessageRouting(msg, &route))
    return core_RouteObjectMessage(msg->target, route, msg->message, msg->wParam, msg->lParam,
                                   _DispatchRoutedObjectMessage, L);

  // Preserve the established path for ordinary queued and native messages.
  // Only explicitly routed Post actions need a retained snapshot because an
  // action can reparent nodes between the tunnel and bubble phases.
  for (struct Object *hobj = msg->target; hobj; hobj = OBJ_GetParent(hobj)) {
    if (_DispatchRoutedObjectMessage(L, hobj, msg->target, msg->message, msg->wParam, msg->lParam))
      return TRUE;
    if (msg->message == ID_Object_Animate) return FALSE;
  }
  return FALSE;
}

int
f_beginDraggingSession(lua_State *L)
{
  //  luaX_parsefield(bool_t, active, 1, lua_toboolean);
  //  luaX_parsefield(bool_t, item, 1, lua_toboolean);
  lua_pushvalue(L, 1);
  lua_setfield(L, LUA_REGISTRYINDEX, DRAG_SESSION);
  return 0;
}

static bool
convert_mouse_message(struct AXmessage* e, uint32_t* out_msg, Node_MouseMessageMsg_t* out_mouse)
{
  *out_mouse = (Node_MouseMessageMsg_t){
    .x = e->x,
    .y = e->y,
    .deltaX = e->dx,
    .deltaY = e->dy,
    .button = kMouseButtonNone,
    .clickCount = 0,
    .timestamp = e->pointer.time,
  };
  if (e->message == kEventScrollWheel && (e->pointer.flags & AX_POINTER_TOUCH)) {
    if (e->pointer.flags & AX_POINTER_SCROLL_BEGIN) out_mouse->scrollPhase = kScrollPhaseBegin;
    else if (e->pointer.flags & AX_POINTER_SCROLL_UPDATE) out_mouse->scrollPhase = kScrollPhaseUpdate;
    else if (e->pointer.flags & AX_POINTER_SCROLL_END) out_mouse->scrollPhase = kScrollPhaseEnd;
    else if (e->pointer.flags & AX_POINTER_SCROLL_CANCEL) out_mouse->scrollPhase = kScrollPhaseCancel;
  }
  switch (e->message) {
    case kEventLeftButtonUp:        *out_msg = ID_Node_LeftButtonUp;        out_mouse->button = kMouseButtonLeft; out_mouse->clickCount = 1; break;
    case kEventRightButtonUp:       *out_msg = ID_Node_RightButtonUp;       out_mouse->button = kMouseButtonRight; out_mouse->clickCount = 1; break;
    case kEventOtherButtonUp:       *out_msg = ID_Node_OtherButtonUp;       out_mouse->button = kMouseButtonMiddle; out_mouse->clickCount = 1; break;
    case kEventLeftButtonDown:      *out_msg = ID_Node_LeftButtonDown;      out_mouse->button = kMouseButtonLeft; break;
    case kEventRightButtonDown:     *out_msg = ID_Node_RightButtonDown;     out_mouse->button = kMouseButtonRight;  break;
    case kEventOtherButtonDown:     *out_msg = ID_Node_OtherButtonDown;     out_mouse->button = kMouseButtonMiddle; break;
    case kEventLeftButtonDragged:   *out_msg = ID_Node_LeftButtonDragged;   out_mouse->button = kMouseButtonLeft; break;
    case kEventRightButtonDragged:  *out_msg = ID_Node_RightButtonDragged;  out_mouse->button = kMouseButtonRight;  break;
    case kEventOtherButtonDragged:  *out_msg = ID_Node_OtherButtonDragged;  out_mouse->button = kMouseButtonMiddle; break;
    case kEventLeftDoubleClick:    *out_msg = ID_Node_LeftDoubleClick;    out_mouse->button = kMouseButtonLeft; out_mouse->clickCount = 2; break;
    case kEventRightDoubleClick:   *out_msg = ID_Node_RightDoubleClick;   out_mouse->button = kMouseButtonRight;  out_mouse->clickCount = 2; break;
    case kEventOtherDoubleClick:   *out_msg = ID_Node_OtherDoubleClick;   out_mouse->button = kMouseButtonMiddle; out_mouse->clickCount = 2; break;
    case kEventMouseMoved:         *out_msg = ID_Node_MouseMoved;         out_mouse->button = kMouseButtonNone; break;
    case kEventScrollWheel:        *out_msg = ID_Node_ScrollWheel;        out_mouse->button = kMouseButtonNone; break;
    default:
      return false;
  }
  return true;
}
//
//static int
//lua_pushmousevent(lua_State* L, struct Object *obj, struct AXmessage* e)
//{
//  struct vec3 point = {LOWORD(e->wParam),HIWORD(e->wParam)};
//#ifdef MOUSE_EVENTS_USE_LOCAL_SPACE
//  if (GetNode2D(obj)) {
//    struct mat4 inv = MAT4_Inverse(&GetNode2D(obj)->Matrix);
//    point = MAT4_MultiplyVector3D(&inv, &point);
//  }
//#endif
//  uint32_t msg;
//  Node_MouseMessageMsg_t mouse;
//  if (!convert_mouse_message(e, &msg, &mouse)) {
//    return 0;
//  }
//  switch (e->message) {
//    case kEventMouseMoved:
//    case kEventLeftButtonDown:
//    case kEventRightButtonDown:
//    case kEventOtherButtonDown:
//    case kEventLeftButtonUp:
//    case kEventRightButtonUp:
//    case kEventOtherButtonUp:
//    case kEventScrollWheel:
//    case kEventLeftButtonDragged:
//    case kEventRightButtonDragged:
//    case kEventOtherButtonDragged:
//      {
//        lua_pushlightuserdata(L, (void*)(intptr_t)msg);
//        lua_gettable(L, LUA_REGISTRYINDEX);
//        // luaL_checktype(L, -1, LUA_TTABLE);
//        lua_pushlightuserdata(L, &mouse);
//        lua_call(L, 1, 1);
//      }
//      // luaX_pushMouse_MouseMessageEventArgs(L, &mouse);
//      return 1;
//    case kEventDragDrop:
//    case kEventDragEnter:
//      lua_getfield(L, LUA_REGISTRYINDEX, DRAG_SESSION);
//      // lua_pushnumber(L, LOWORD(e->wParam));
//      // lua_pushnumber(L, HIWORD(e->wParam));
//      lua_pushnumber(L, point.x);
//      lua_pushnumber(L, point.y);
//      return 3;
//    default:
//      return 0;
//  }
//}

static void
process_dragndrop(lua_State *L, struct AXmessage *e, struct Object *sender)
{
  switch (e->message) {
    case kEventLeftButtonDown:
    case kEventRightButtonDown:
    case kEventOtherButtonDown:
      OBJ_SetFocus(sender);
      break;
    case kEventLeftButtonUp:
      OBJ_SetFocus(sender);
      if (lua_getfield(L, LUA_REGISTRYINDEX, DRAG_SESSION) == LUA_TTABLE) {
        luaX_parsefield(bool_t, active, -1, lua_toboolean);
        luaX_parsefield(struct Object *, view, -1, luaX_checkObject);
        if (active) {
          if (GetNode(view)) {
            GetNode(view)->Visible = FALSE;
          }
          e->message = ID_Node_DragDrop;
        }
      }
      lua_pop(L, 1);
      break;
    case kEventLeftButtonDragged:
      if (lua_getfield(L, LUA_REGISTRYINDEX, DRAG_SESSION) == LUA_TTABLE) {
        luaX_parsefield(bool_t, active, -1, lua_toboolean);
        luaX_parsefield(uint32_t, startloc, -1, (uint32_t)luaL_optinteger, -1);
        luaX_parsefield(struct Object *, view, -1, luaX_checkObject);
        uint16_t sx = LOWORD(startloc), sy = HIWORD(startloc);
        if (startloc == -1) {
          lua_pushinteger(L, e->wParam);
          lua_setfield(L, -2, "startloc");
        } else if (abs(sx-e->x)>DRAG_THRESHOLD||abs(sy-e->y)>DRAG_THRESHOLD) {
          lua_pushboolean(L, TRUE);
          lua_setfield(L, -2, "active");
          active = TRUE;
        }
        if (active) {
          e->message = ID_Node_DragEnter;
          if (view && GetNode(view)) {
            GetNode(view)->Visible = TRUE;
          }
          if (view && GetNode2D(view)) {
            GetNode2D(view)->LayoutTransform.translation = (struct vec2){e->x,e->y};
          }
        }
      }
      lua_pop(L, 1);
      break;
  }
}

void axBuildModifiersString(wParam_t wParam, char* buf, size_t size);
void axKeyEventToText(struct AXmessage const* e, char* buf, size_t size);

static bool
build_key_msg(struct AXmessage const* e, Node_KeyMessageMsg_t* key, uint32_t *msg)
{
  static char modifiersString[MAX_PROPERTY_STRING];
  static char hotKey[MAX_PROPERTY_STRING];
  static char text[MAX_PROPERTY_STRING];
  switch (e->message) {
    case kEventKeyDown: *msg = ID_Node_KeyDown; break;
    case kEventKeyUp:   *msg = ID_Node_KeyUp; break;
    case kEventChar:    *msg = ID_Node_TextInput; break;
    default:
      return false;
  }
  key->keyCode = e->keyCode;
  key->character = *(unsigned char*)&e->lParam;
  key->modifiers = e->wParam & (AX_MOD_SHIFT|AX_MOD_CTRL|AX_MOD_ALT|AX_MOD_CMD);
  key->modifiersString = modifiersString;
  key->hotKey = hotKey;
  key->text = text;
  axKeyEventToText(e, text, sizeof(text));
  axBuildModifiersString(e->wParam, modifiersString, sizeof(modifiersString));
  snprintf(hotKey, sizeof(hotKey), "%s%s", key->modifiersString, key->text);
  return true;
}

static bool_t
send_scroll(lua_State *L, struct Object *target, Node_MouseMessageMsg_t *mouse)
{
  return CORE_HandleObjectMessage(L, &(struct AXmessage) {
    .target = target, .message = ID_Node_ScrollWheel, .lParam = mouse,
  });
}

static bool_t
pointer_target_attached(struct Object *root, struct Object *target)
{
  for (struct Object *node = target; node; node = OBJ_GetParent(node)) {
    if (GetScreen(node) && !GetScreen(node)->Visible) return FALSE;
    if (GetNode(node) && OBJ_IsHidden(node)) return FALSE;
    struct Node2D *view = GetNode2D(node);
    if (view && view->IgnoreHitTest) return FALSE;
    if (node == root) return TRUE;
  }
  return FALSE;
}

/* Keep the initial target pinned even when zoom moves it away from the hit. */
static bool_t
handle_pinch(lua_State *L, struct Object *root, ax_gesture_t const *gesture)
{
  while (OBJ_GetNext(root)) root = OBJ_GetNext(root);
  lua_rawgetp(L, LUA_REGISTRYINDEX, &pinch_capture_key);
  struct Object *target = lua_isnil(L, -1) ? NULL : luaX_checkObject(L, -1);
  if (target && (gesture->phase == AX_GESTURE_BEGIN || !pointer_target_attached(root, target))) {
    UI_Pinch(target, &(ax_gesture_t){ .phase = AX_GESTURE_CANCEL });
    target = NULL;
  }
  if (gesture->phase == AX_GESTURE_BEGIN) {
    target = (struct Object *)_SendMessage(root, Node, HitTest, gesture->x, gesture->y);
    while (target) {
      struct Node2D *node = GetNode2D(target);
      if (node && (node->ZoomEnabled || GetPinchManipulator(target))) break;
      target = OBJ_GetParent(target);
    }
  }
  if (target) UI_Pinch(target, gesture);
  if (target && gesture->phase < AX_GESTURE_END) luaX_pushObject(L, target);
  else lua_pushnil(L);
  lua_rawsetp(L, LUA_REGISTRYINDEX, &pinch_capture_key);
  lua_pop(L, 1);
  return target != NULL;
}

/* Capture a native scroll container, not the item that happened to be hit.
   Its userdata keeps it alive until release even if scrolling rebuilds items. */
static bool_t
handle_touch_scroll(lua_State *L, struct Object *root, struct AXmessage *event)
{
  uint32_t ignored;
  Node_MouseMessageMsg_t mouse;
  convert_mouse_message(event, &ignored, &mouse);
  lua_rawgetp(L, LUA_REGISTRYINDEX, &scroll_capture_key);
  struct Object *captured = NULL, *owner = NULL;
  if (lua_istable(L, -1)) {
    lua_geti(L, -1, 1); owner = luaX_checkObject(L, -1); lua_pop(L, 1);
    lua_geti(L, -1, 2); captured = luaX_checkObject(L, -1); lua_pop(L, 1);
  }
  if (captured && (mouse.scrollPhase == kScrollPhaseBegin || owner != root || !pointer_target_attached(root, captured))) {
    Node_MouseMessageMsg_t cancel = mouse;
    cancel.scrollPhase = kScrollPhaseCancel;
    send_scroll(L, captured, &cancel);
    captured = NULL;
  }
  lua_pop(L, 1);
  if (mouse.scrollPhase == kScrollPhaseBegin) {
    struct Object *hit = (struct Object *)_SendMessage(root, Node, HitTest, event->x, event->y);
    for (struct Object *node = hit; node; node = OBJ_GetParent(node)) {
      struct Node2D *view = GetNode2D(node);
      if (view && ((view->Overflow.x == kOverflowScroll &&
                    view->_node->Size.Axis[0].Scroll * view->Zoom > view->_node->Size.Axis[0].Actual) ||
                   (view->Overflow.y == kOverflowScroll &&
                    view->_node->Size.Axis[1].Scroll * view->Zoom > view->_node->Size.Axis[1].Actual))) {
        captured = node;
        break;
      }
    }
  }
  bool_t handled = captured && send_scroll(L, captured, &mouse);
  if (mouse.scrollPhase == kScrollPhaseEnd || mouse.scrollPhase == kScrollPhaseCancel)
    captured = NULL;
  if (captured) {
    lua_createtable(L, 2, 0);
    luaX_pushObject(L, root); lua_seti(L, -2, 1);
    luaX_pushObject(L, captured); lua_seti(L, -2, 2);
  } else lua_pushnil(L);
  lua_rawsetp(L, LUA_REGISTRYINDEX, &scroll_capture_key);
  return handled;
}

void CORE_UpdateHover(void);

LRESULT
UI_HandleMouseEvent(lua_State* L, struct Object *root, struct AXmessage* e)
{
  uint16_t x = LOWORD(e->wParam), y = HIWORD(e->wParam);
  struct Object *sender = NULL;
  bool_t success = FALSE;
  // A finger leaves no pointer behind, so touch never hovers; it also clears
  // a hover left by a trackpad or pencil.
  bool_t const touch = (e->pointer.flags & AX_POINTER_TOUCH) != 0;
  if (touch || e->message == kEventLeftButtonDown ||
      e->message == kEventRightButtonDown || e->message == kEventOtherButtonDown)
    CORE_SetKeyboardNavigation(FALSE);
  if (touch) {
    OBJ_SetHover(NULL);
    CORE_UpdateHover();
  }
  while (OBJ_GetNext(root)) {
    root = OBJ_GetNext(root);
  }
  if (e->message == kEventScrollWheel && (e->pointer.flags & AX_POINTER_TOUCH) &&
      (e->pointer.flags & (AX_POINTER_SCROLL_BEGIN | AX_POINTER_SCROLL_UPDATE |
                          AX_POINTER_SCROLL_END | AX_POINTER_SCROLL_CANCEL)))
    return handle_touch_scroll(L, root, e);
  // If the focused object has the OF_NOACTIVATE flag, we need to check
  // if the mouse event is targeting it or any of its parents before falling back
  // to hit testing from the root. This allows for interactive elements that
  // don't take focus (e.g. scrollbars) to still receive mouse events without
  // disrupting keyboard focus.
  struct Object *focused = core_GetFocus();
  if (e->message == kEventLeftButtonDragged || e->message == kEventLeftButtonUp) {
    for (struct Object *it = focused; it; it = OBJ_GetParent(it)) {
      if (!InputManipulator_Captures(it, e->message) && !(OBJ_GetFlags(it) & OF_POINTER_CAPTURE))
        continue;
      if (pointer_target_attached(root, it)) {
        sender = it;
        goto handle;
      }
      // An ancestor may have claimed a swipe and disabled its content for
      // hit testing. End the captured press before routing the swipe release.
      _SendMessage(it, Node, PointerCanceled);
      focused = core_GetFocus();
      break;
    }
  }
  if (focused && OBJ_GetFlags(focused)&OF_NOACTIVATE) {
    if ((sender = (struct Object *)_SendMessage(focused, Node, HitTest, x, y)))
      goto handle;
    if (e->message == kEventLeftButtonDown) {
      for (struct Object *mod = focused, *p = OBJ_GetParent(focused);
           mod && (OBJ_GetFlags(mod)&OF_NOACTIVATE);
           mod = p, p = p?OBJ_GetParent(p):NULL)
      {
        if ((sender = (struct Object *)_SendMessage(mod, Node, HitTest, x, y)))
          goto handle;
        OBJ_RemoveFromParent(mod);
      }
      return TRUE;
    }
  }
  
  // Perform hit testing from the root if we didn't find a target through
  // the focused object path
  sender = (struct Object *)_SendMessage(root, Node, HitTest, x, y);
  if (focused && focused != sender &&
      (e->message == kEventLeftButtonUp || e->message == kEventLeftButtonDragged)) {
    struct Button *button = GetButton(focused);
    struct Input *input = GetInput(focused);
    if ((button && button->_pressActive) || (input && input->_pointerPressed) ||
        GetInputManipulator(focused))
      _SendMessage(focused, Node, MouseLeave);
  }
  if (!sender) {
    if (GetPopup(root) && e->message == kEventLeftButtonDown)
      _SendMessage(root, Popup, InputOutside);
    if (e->message == kEventMouseMoved || e->message == kEventLeftButtonDragged)
      CORE_UpdateHover();
    return FALSE;
  }
  
handle:
  
  // If the event is a mouse down or drag, we need to check if there's
  // an active drag session in order to properly route drag and drop events.
  // This is necessary because once a drag session is active, the mouse events
  // will be captured by the drag and drop system and won't go through the normal
  // hit testing and routing process.
  process_dragndrop(L, e, sender);
  
  uint32_t msg;
  Node_MouseMessageMsg_t mouse;
  convert_mouse_message(e, &msg, &mouse);

  // Route the event up the parent chain until it's handled.
  success = CORE_HandleObjectMessage(L, &(struct AXmessage) {
    .target = sender,
    .message = msg,
    .wParam = 0,
    .lParam = &mouse,
  });
  
  // If the event wasn't handled by any object in the hierarchy, we still
  // need to process drag and drop events in order to properly update the
  // drag session state and visibility of the dragged view. For example,
  // if the user releases the mouse button to drop an item, we need to clear
  // the drag session and make the dragged view visible again, even if the
  // drop target doesn't handle the event.
  switch (e->message) {
    case kEventMouseMoved:
      if (touch) OBJ_SetHover(NULL);
      CORE_UpdateHover();
      break;
    case kEventDragDrop:
      lua_pushnil(L);
      lua_setfield(L, LUA_REGISTRYINDEX, DRAG_SESSION);
      break;
    case kEventLeftButtonUp:
      lua_pushnil(L);
      lua_setfield(L, LUA_REGISTRYINDEX, DRAG_SESSION);
      break;
  }
  return success || e->message == ID_Node_DragEnter;
}

bool_t
UI_HandleKeyEvent(lua_State *L, struct AXmessage* e)
{
  uint32_t msg;
  struct Node_KeyMessageEventArgs key = {0};
  if (!build_key_msg(e, &key, &msg)) {
    return FALSE;
  }
  if (msg == ID_Node_KeyDown) CORE_SetKeyboardNavigation(TRUE);
  bool_t handled = core_GetFocus() && CORE_HandleObjectMessage(L, &(struct AXmessage) {
    .target = core_GetFocus(),
    .message = msg,
    .wParam = 0,
    .lParam = &key,
  });
  /* Only native Char events carry translated text. KeyDown is for shortcuts
     and navigation; its key-name text is never user input. */
  return handled;
  // for (struct Object *obj = core_GetFocus(); obj; obj = OBJ_GetParent(obj)) {
  //   lpcString_t szCallback = OBJ_FindCallbackForID(obj, e->message);
  //   if (szCallback) {
  //     luaX_import(L, "orca", "async");
  //     luaX_pushObject(L, obj);
  //     //      lua_getfield(L, -1, OBJ_FindCallbackForID(obj, e->message));
  //     lua_getfield(L, -1, "handleEvent");
  //     lua_insert(L, -2); // Move callback before obj
  //     lua_pushstring(L, szCallback);
  //     luaX_pushObject(L, core_GetFocus());
  //     Keyboard_KeyMessageMsg_t key = {0};
  //     build_key_msg(e, &key);
  //     luaX_pushKeyboard_KeyMessageEventArgs(L, &key);
  //     /* Stack: [orca.async, obj.handleEvent, obj, szCallback, focusedObj, keyMsg]
  //      * Calls: obj.handleEvent(obj, szCallback, focusedObj, keyMsg) */
  //     if (lua_pcall(L, 5, 1, 0) != LUA_OK) {
  //       Con_Error("%s(): %s", szCallback, luaL_checkstring(L, -1));
  //       lua_pop(L, 1);
  //     }
  //     return TRUE;
  //   }
  //   if (send_key_message(obj, e)) {
  //     return TRUE;
  //   }
  // }
  // return FALSE;
}


LRESULT ui_handle_event(lua_State *L, struct AXmessage* msg) {
  switch (msg->message) {
    case ORCA_EVENT_IME: {
      struct Object *focus = core_GetFocus();
      struct OrcaIMEEvent const *ime = msg->lParam;
      if (!ime || !msg->ownedPayload || !GetInput(focus)) return FALSE;
      char const *text = ime->hasText ? ime->text : NULL;
      switch (msg->wParam) {
        case ORCA_IME_UPDATE:
          return _SendMessage(focus, Input, UpdateCompositionText, .Text = text, .Cursor = ime->cursor);
        case ORCA_IME_COMMIT:
          return _SendMessage(focus, Input, CommitCompositionText, .Text = text,
                              .UseCursor = ime->cursor >= 0, .Cursor = ime->cursor);
        case ORCA_IME_CANCEL:
          return _SendMessage(focus, Input, CancelCompositionText);
        case ORCA_IME_DELETE:
          return _SendMessage(focus, Input, DeleteSurroundingText,
                              .Before = ime->before, .After = ime->after,
                              .CodePoints = ime->codePoints);
        default: return FALSE;
      }
    }
    case kEventPointerCancel: {
      lua_pushnil(L);
      lua_setfield(L, LUA_REGISTRYINDEX, DRAG_SESSION);
      bool_t canceled = handle_pinch(L, msg->target, &(ax_gesture_t){ .phase = AX_GESTURE_CANCEL });
      struct AXmessage scroll = { .message = kEventScrollWheel, .target = msg->target,
        .pointer = { .flags = AX_POINTER_TOUCH | AX_POINTER_SCROLL_CANCEL, .time = msg->pointer.time } };
      canceled |= handle_touch_scroll(L, msg->target, &scroll);
      struct Object *focus = core_GetFocus();
      if (!focus || !pointer_target_attached(msg->target, focus)) return canceled;
      CORE_HandleObjectMessage(L, &(struct AXmessage){ .target = focus, .message = ID_Node_PointerCanceled });
      return TRUE;
    }
    case kEventGesture:
      return handle_pinch(L, msg->target, &msg->gesture);
    case kEventTimer: {
      if (!msg->target) return FALSE;
      struct Object_TimerEventArgs objectTick = { .timerId = (int)msg->wParam };
      struct Timer_TickEventArgs tick = { .timerId = (int)msg->wParam };
      struct AXmessage event = *msg;
      event.message = GetTimer(msg->target) ? ID_Timer_Tick : ID_Object_Timer;
      event.lParam = GetTimer(msg->target) ? (void *)&tick : (void *)&objectTick;
      return CORE_HandleObjectMessage(L, &event);
    }
    case kEventLeftButtonDown:
    case kEventRightButtonDown:
    case kEventOtherButtonDown:
    case kEventLeftButtonUp:
    case kEventRightButtonUp:
    case kEventOtherButtonUp:
    case kEventLeftButtonDragged:
    case kEventRightButtonDragged:
    case kEventOtherButtonDragged:
    case kEventLeftDoubleClick:
    case kEventRightDoubleClick:
    case kEventOtherDoubleClick:
    case kEventMouseMoved:
    case kEventScrollWheel:
      return UI_HandleMouseEvent(L, msg->target, msg);
    case kEventKeyDown:
    case kEventKeyUp:
    case kEventChar:
      return UI_HandleKeyEvent(L, msg);
    case kEventModifiersChanged:
      /* Flags-changed is a Cocoa-only modifier-state notification. It does
         not map cleanly to an Orca object callback, so ignore it here rather
         than routing the raw NSWindow* into the object bridge. */
      return FALSE;
    case kEventResumeCoroutine:
    case kEventStopCoroutine:
      /* Coroutine events carry a lua_State* as target, not an Object.
         Let CORE_ProcessMessage handle them; do not pass to CORE_HandleObjectMessage. */
      return FALSE;
    default:
      return CORE_HandleObjectMessage(L, msg);
  }
  return FALSE;
}
