#include <include/api.h>
#include <include/orca.h>
#include <include/renderer.h>

#include <SceneKit/SceneKit.h>
#include <renderer/renderer.h>

#include <math.h>
#include <stdlib.h>

static float
_Distance3(struct vec3 a, struct vec3 b)
{
  float x = b.x - a.x;
  float y = b.y - a.y;
  float z = b.z - a.z;
  return sqrtf(x * x + y * y + z * z);
}

static struct vec3
_Along(struct vec3 from, struct vec3 to, float distance, float length)
{
  float t = length > 0 ? distance / length : 0;
  return (struct vec3){ from.x + (to.x - from.x) * t,
                        from.y + (to.y - from.y) * t,
                        from.z + (to.z - from.z) * t };
}

static struct vec3
_SamplePath(struct vec3 const* points, float const* lengths, size_t count,
            float distance, bool_t looping)
{
  if (count < 2) return points[0];

  size_t segmentCount = looping ? count : count - 1;
  float total = 0;
  for (size_t i = 0; i < segmentCount; ++i) total += lengths[i];
  if (total <= 0) return points[0];

  if (looping) {
    distance = fmodf(distance, total);
    if (distance < 0) distance += total;
  } else {
    if (distance < 0) {
      for (size_t i = 0; i < segmentCount; ++i) {
        if (lengths[i] > 0)
          return _Along(points[i], points[i + 1], distance, lengths[i]);
      }
    }
    if (distance > total) {
      for (size_t i = segmentCount; i-- > 0;) {
        if (lengths[i] > 0) {
          struct vec3 end = points[(i + 1) % count];
          return _Along(end, points[i], total - distance, lengths[i]);
        }
      }
    }
  }

  float traversed = 0;
  for (size_t i = 0; i < segmentCount; ++i) {
    float length = lengths[i];
    if (length > 0 && distance <= traversed + length) {
      return _Along(points[i], points[(i + 1) % count],
                    distance - traversed, length);
    }
    traversed += length;
  }
  return points[count - 1];
}

HANDLER(TrajectoryList3D, Node, UpdateMatrix)
{
  struct vec3* points = NULL;
  float* lengths = NULL;
  size_t pointCount = 0;
  struct Object* trajectory = CMP_GetObject(pTrajectoryList3D->Trajectory);

  if (trajectory) {
    FOR_EACH_OBJECT(pointObject, trajectory)
    {
      if (GetTrajectoryPoint(pointObject)) pointCount++;
    }
  }

  if (pointCount) {
    points = malloc(pointCount * sizeof(*points));
    lengths = calloc(pointCount, sizeof(*lengths));
    if (!points || !lengths) {
      free(points);
      free(lengths);
      points = NULL;
      lengths = NULL;
      pointCount = 0;
    } else {
      size_t i = 0;
      FOR_EACH_OBJECT(pointObject, trajectory)
      {
        struct TrajectoryPoint* point = GetTrajectoryPoint(pointObject);
        if (point) points[i++] = point->Position;
      }
      pointCount = i;
      for (i = 0; i + 1 < pointCount; ++i)
        lengths[i] = _Distance3(points[i], points[i + 1]);
      if (pointCount > 1 && pTrajectoryList3D->Looping)
        lengths[pointCount - 1] = _Distance3(points[pointCount - 1], points[0]);
    }
  }

  struct mat4 Node3D_ContentMatrix(struct Object *, struct Node3D *, Node_UpdateMatrixMsgPtr);
  struct Node3D *node = GetNode3D(hObject);
  struct mat4 matrix = Node3D_ContentMatrix(hObject, node, pUpdateMatrix);
  float centerDistance = 0;
  if (pointCount > 1) {
    size_t segmentCount = pTrajectoryList3D->Looping ? pointCount : pointCount - 1;
    float total = 0;
    for (size_t i = 0; i < segmentCount; ++i) total += lengths[i];
    centerDistance = total * 0.5f;
  }

  int childCount = 0;
  if (pTrajectoryList3D->Looping)
    FOR_EACH_OBJECT(child, hObject) if (GetNode3D(child)) childCount++;
  int childIndex = 0;
  FOR_EACH_OBJECT(child, hObject)
  {
    struct Node3D *item = GetNode3D(child);
    if (!item) continue;
    float relative = (float)childIndex - pTrajectoryList3D->SelectedItemIndex;
    if (childCount) relative -= childCount * floorf(relative / childCount + 0.5f);
    float offset = fminf(1, fmaxf(-1, -relative));
    struct vec3 position;
    if (pointCount > 1) {
      position = _SamplePath(points, lengths, pointCount,
                             centerDistance + relative * pTrajectoryList3D->Spacing,
                             pTrajectoryList3D->Looping);
    } else {
      position = (struct vec3){ relative * pTrajectoryList3D->Spacing, 0, 0 };
    }
    item->CalculatedOffset = offset * 0.5f + 0.5f;

    struct mat4 childParent = matrix;
    MAT4_Translate(&childParent, &position);
    _SendMessage(child, Node, UpdateMatrix,
                 .parent = childParent,
                 .opacity = node->_opacity,
                 .force = pUpdateMatrix->force);
    childIndex++;
  }

  free(points);
  free(lengths);
  return TRUE;
}
