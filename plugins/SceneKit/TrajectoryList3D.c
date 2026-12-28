#include <include/api.h>
#include <include/orca.h>
#include <include/geometry.h>
#include <include/renderer.h>

#include <SceneKit/SceneKit.h>
#include <renderer/renderer.h>

#include <stdlib.h>

HANDLER(TrajectoryList3D, Node, UpdateMatrix)
{
  struct vec3* points = NULL;
  struct GeoPath path = {0};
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
    if (!points) {
      pointCount = 0;
    } else {
      size_t i = 0;
      FOR_EACH_OBJECT(pointObject, trajectory)
      {
        struct TrajectoryPoint* point = GetTrajectoryPoint(pointObject);
        if (point) points[i++] = point->Position;
      }
      pointCount = i;
      struct Trajectory* shape = GetTrajectory(trajectory);
      enum GeoPathInterpolation interpolation =
        shape && shape->Interpolation == kTrajectoryInterpolationCatmullRom
          ? kGeoPathCatmullRom : kGeoPathLinear;
      if (!GeoPath_Init(&path, points, pointCount, interpolation,
                        pTrajectoryList3D->Looping, 32)) {
        pointCount = 0;
      }
    }
  }
  free(points);

  struct mat4 Node3D_ContentMatrix(struct Object *, struct Node3D *, Node_UpdateMatrixMsgPtr);
  struct Node3D *node = GetNode3D(hObject);
  struct mat4 matrix = Node3D_ContentMatrix(hObject, node, pUpdateMatrix);
  float centerDistance = 0;
  if (pointCount > 1) centerDistance = path.length * 0.5f;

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
    if (pointCount > 1 && path.count) {
      position = GeoPath_Sample(
        &path, centerDistance + relative * pTrajectoryList3D->Spacing,
        pTrajectoryList3D->Looping, !pTrajectoryList3D->Looping);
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

  GeoPath_Destroy(&path);
  return TRUE;
}
