#pragma once

#include <include/orca.h>

bool_t CORE_HandleObjectMessage(lua_State *L, struct AXmessage *msg);
bool_t InputManipulator_Captures(struct Object *object, uint32_t message);
void UI_SyncNativeScroll(struct Object *object, struct vec2 offset, uint32_t timestamp,
                         bool_t dragging, bool_t decelerating);
void UI_UpdateZoom(struct Object *object, struct Node2D *node);
void UI_Pinch(struct Object *object, ax_gesture_t const *gesture);
bool_t Input_GetHighlight(struct Object *object, struct vec2 *range);
