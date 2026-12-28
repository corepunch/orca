#include <UIKit/UIKit.h>

#include <include/api.h>

#include <filesystem/filesystem.h>

HANDLER(PrefabView2D, Object, Start)
{
  struct Property *p = OBJ_FindLongProperty(hObject, ID_PrefabView2D_Prefab);
  if (p) PROP_SetFlag(p, PF_USED_IN_TRIGGER);
  if ((pPrefabView2D->Prefab && *pPrefabView2D->Prefab)) {
    axPostMessageW(hObject, ID_Node_LoadView, 0, NULL);
  }
  return FALSE;
}

HANDLER(PrefabView2D, Object, PropertyChanged)
{
  if (!pPropertyChanged->Property) return FALSE;
  uint32_t changed = PROP_GetLongIdentifier(pPropertyChanged->Property);
  if (changed == ID_PrefabView2D_Prefab) {
    axPostMessageW(hObject, ID_Node_LoadView, 0, NULL);
  }
  return FALSE;
}

HANDLER(PrefabView2D, Node, LoadView)
{
  if (pPrefabView2D->Prefab && *pPrefabView2D->Prefab) {
    bool_t succeeded = FALSE;
    OBJ_Clear(hObject);
    struct Object *loaded = FS_LoadObject(pPrefabView2D->Prefab);
    if (loaded) {
      OBJ_AddChild(hObject, loaded);
      succeeded = TRUE;
    } else {
      Con_Error("Failed to load prefab '%s'", pPrefabView2D->Prefab);
    }
    _SendMessage(hObject, PrefabView2D, LoadCompleted,
                 .Prefab = pPrefabView2D->Prefab,
                 .Succeeded = succeeded);
  }
  return TRUE;
}
