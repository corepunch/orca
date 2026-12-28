// Full-range synchronous layout results, independent of pointer width. Keep
// the existing whole-point rounding and legacy packed returns (saturated above
// 65535) for source compatibility with native controls.
#ifndef ORCA_UIKIT_LAYOUT_H
#define ORCA_UIKIT_LAYOUT_H

#include <math.h>
#include <float.h>
#include <UIKit/UIKit.h>

// Finds the point on the node's plane (z = 0) that projects to (x, y). This
// stays exact when the matrix carries perspective, as during a turnstile.
static inline struct vec3 Node2D_ToLocalPoint(struct Node2D *pNode2D, float x, float y) {
  float const *m = pNode2D->Matrix.v;
  float a = m[0] - x * m[3], b = m[4] - x * m[7], e = x * m[15] - m[12];
  float c = m[1] - y * m[3], d = m[5] - y * m[7], f = y * m[15] - m[13];
  float det = a * d - b * c;
  if (fabsf(det) < 1e-12f) return (struct vec3){ -FLT_MAX, -FLT_MAX, 0 };
  return (struct vec3){ (e * d - b * f) / det, (a * f - e * c) / det, 0 };
}

bool_t Node2D_ContainsPoint(struct Node2D *node, float x, float y);

static inline LRESULT
Layout_Result(float *resultWidth, float *resultHeight, float width, float height)
{
  bool_t outputRequested = isnan(*resultWidth) && isnan(*resultHeight);
  *resultWidth = isfinite(width) ? floorf(fmaxf(0, width)) : 0;
  *resultHeight = isfinite(height) ? floorf(fmaxf(0, height)) : 0;
  uint16_t low = (uint16_t)fminf(*resultWidth, UINT16_MAX);
  uint16_t high = (uint16_t)fminf(*resultHeight, UINT16_MAX);
  LRESULT packed = MAKEDWORD(low, high);
  // A zero-sized result is still handled; do not dispatch the base override.
  return packed || !outputRequested ? packed : TRUE;
}

#define Layout_Return(args, width, height) \
  Layout_Result(&(args)->ResultWidth, &(args)->ResultHeight, (width), (height))

static inline struct Size
Layout_SendMeasure(struct Object *object, uint32_t message, Node2D_MeasureMsgPtr args)
{
  args->ResultWidth = args->ResultHeight = NAN;
  LRESULT result = OBJ_SendMessageW(object, message, 0, args);
  return (struct Size){ isnan(args->ResultWidth) ? LOWORD(result) : args->ResultWidth,
                        isnan(args->ResultHeight) ? HIWORD(result) : args->ResultHeight };
}

static inline struct Size
Layout_SendArrange(struct Object *object, uint32_t message, Node2D_ArrangeMsgPtr args)
{
  args->ResultWidth = args->ResultHeight = NAN;
  LRESULT result = OBJ_SendMessageW(object, message, 0, args);
  return (struct Size){ isnan(args->ResultWidth) ? LOWORD(result) : args->ResultWidth,
                        isnan(args->ResultHeight) ? HIWORD(result) : args->ResultHeight };
}

#define Layout_Measure(object, ...) \
  Layout_SendMeasure((object), ID_Node2D_Measure, &(Node2D_MeasureMsg_t){ __VA_ARGS__ })
#define Layout_MeasureOverride(object, ...) \
  Layout_SendMeasure((object), ID_Node2D_MeasureOverride, &(Node2D_MeasureMsg_t){ __VA_ARGS__ })
#define Layout_Arrange(object, ...) \
  Layout_SendArrange((object), ID_Node2D_Arrange, &(Node2D_ArrangeMsg_t){ __VA_ARGS__ })
#define Layout_ArrangeOverride(object, ...) \
  Layout_SendArrange((object), ID_Node2D_ArrangeOverride, &(Node2D_ArrangeMsg_t){ __VA_ARGS__ })

#endif
