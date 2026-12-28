#include <SceneKit/SceneKit.h>

struct mat4
Node3D_ContentMatrix(struct Object *hObject, struct Node3D *pNode3D, Node_UpdateMatrixMsgPtr pUpdateMatrix)
{
  struct mat4 renderMatrix;
  struct mat4 layoutMatrix;
  struct mat4 matrix;
  struct transform3 /*const*/* renderTransform3D = &(pNode3D->RenderTransform);
  struct transform3 const* layoutTransform3D = &(pNode3D->LayoutTransform);
  struct vec3 pivot = pNode3D->RenderTransformOrigin;
  struct vec3 contentOffset = pNode3D->ContentOffset;

  layoutMatrix = transform3_ToMatrix3D(layoutTransform3D, &(struct vec3){0});
  renderMatrix = transform3_ToMatrix3D(renderTransform3D, &pivot);

  matrix = MAT4_Multiply(&layoutMatrix, &renderMatrix);

  pNode3D->Matrix = MAT4_Multiply(&pUpdateMatrix->parent, &matrix);
  pNode3D->_opacity = GetNode(hObject)->Opacity * pUpdateMatrix->opacity;

  matrix = pNode3D->Matrix;

  MAT4_Translate(&matrix, &contentOffset);

  return matrix;
}

HANDLER(Node3D, Node, UpdateMatrix)
{
  struct mat4 matrix = Node3D_ContentMatrix(hObject, pNode3D, pUpdateMatrix);
  FOR_EACH_CHILD(hObject, _SendMessage, Node, UpdateMatrix,
                   .parent = matrix,
                   .opacity = pNode3D->_opacity,
                 );

  return TRUE;
}
