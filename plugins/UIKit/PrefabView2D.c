#include <UIKit/UIKit.h>

#include <include/api.h>

#include <filesystem/filesystem.h>

#include <stdlib.h>
#include <string.h>

static void
PrefabView2D_CancelLoad(struct Object* object, struct PrefabView2D* view)
{
  if (view->_loadTimer) OBJ_CancelTimer(object, view->_loadTimer);
  view->_loadTimer = 0;
  view->_asyncRequested = FALSE;
  if (view->_load) FS_CancelSceneLoad(view->_load);
  view->_load = NULL;
  free((void*)view->_loadPath);
  view->_loadPath = NULL;
}

static void
PrefabView2D_SendResult(struct Object* object, lpcString_t path,
                        bool_t succeeded, bool_t asynchronous)
{
  _SendMessage(object, PrefabView2D, LoadCompleted,
               .Prefab = path, .PrefabTemplate = path, .Succeeded = succeeded);
  if (asynchronous)
    _SendMessage(object, PrefabView2D, AsynchronousLoadCompleted,
                 .Prefab = path, .PrefabTemplate = path, .Succeeded = succeeded);
}

static bool_t
PrefabView2D_Attach(struct Object* object, struct Object* loaded)
{
  if (!loaded) return FALSE;
  OBJ_Clear(object);
  OBJ_AddChild(object, loaded);
  OBJ_ReleaseRef(loaded);
  return TRUE;
}

HANDLER(PrefabView2D, Object, Start)
{
  struct Property *p = OBJ_FindLongProperty(hObject, ID_PrefabView2D_Prefab);
  if (p) PROP_SetFlag(p, PF_USED_IN_TRIGGER);
  if (pPrefabView2D->Prefab && *pPrefabView2D->Prefab)
    axPostMessageW(hObject, ID_Node_LoadView, 0, NULL);
  return FALSE;
}

HANDLER(PrefabView2D, Object, PropertyChanged)
{
  if (!pPropertyChanged->Property) return FALSE;
  if (PROP_GetLongIdentifier(pPropertyChanged->Property) == ID_PrefabView2D_Prefab) {
    PrefabView2D_CancelLoad(hObject, pPrefabView2D);
    axPostMessageW(hObject, ID_Node_LoadView, 0, NULL);
  }
  return FALSE;
}

HANDLER(PrefabView2D, Node, LoadView)
{
  // Object.Start can queue LoadView before a trigger dispatches an explicit
  // async request. Let that request own the slot if it has already begun.
  if (pPrefabView2D->_asyncRequested) return TRUE;
  PrefabView2D_CancelLoad(hObject, pPrefabView2D);
  if (!pPrefabView2D->Prefab || !*pPrefabView2D->Prefab) return TRUE;
  struct Object *loaded = FS_LoadObject(pPrefabView2D->Prefab);
  bool_t succeeded = PrefabView2D_Attach(hObject, loaded);
  if (!succeeded) Con_Error("Failed to load prefab '%s'", pPrefabView2D->Prefab);
  PrefabView2D_SendResult(hObject, pPrefabView2D->Prefab, succeeded, FALSE);
  return TRUE;
}

HANDLER(PrefabView2D, PrefabView2D, StartAsynchronousLoad)
{
  lpcString_t path = pStartAsynchronousLoad ? pStartAsynchronousLoad->PrefabTemplate : NULL;
  if (!path || !*path) path = pStartAsynchronousLoad ? pStartAsynchronousLoad->Prefab : NULL;
  if (!path || !*path) path = pPrefabView2D->Prefab;
  PrefabView2D_CancelLoad(hObject, pPrefabView2D);
  if (!path || !*path) return FALSE;

  pPrefabView2D->_asyncRequested = TRUE;
  pPrefabView2D->_loadPath = strdup(path);
  pPrefabView2D->_load = pPrefabView2D->_loadPath
                           ? FS_BeginSceneLoad(pPrefabView2D->_loadPath) : NULL;
  if (pPrefabView2D->_load)
    pPrefabView2D->_loadTimer = OBJ_SetTimer(hObject, 8);
  if (!pPrefabView2D->_loadTimer) {
    PrefabView2D_CancelLoad(hObject, pPrefabView2D);
    Con_Error("Failed to start asynchronous prefab load '%s'", path);
    PrefabView2D_SendResult(hObject, path, FALSE, TRUE);
    return FALSE;
  }
  return TRUE;
}

HANDLER(PrefabView2D, Object, Timer)
{
  if (!pTimer || pTimer->timerId != pPrefabView2D->_loadTimer ||
      !pPrefabView2D->_load) return FALSE;
  int timerId = pTimer->timerId;
  struct SceneLoad *load = pPrefabView2D->_load;
  pPrefabView2D->_load = NULL;
  struct Object *loaded = NULL;
  if (!FS_PollSceneLoad(load, &loaded)) {
    if (pPrefabView2D->_loadTimer == timerId) pPrefabView2D->_load = load;
    else FS_CancelSceneLoad(load);
    return TRUE;
  }
  if (pPrefabView2D->_loadTimer != timerId) {
    if (loaded) OBJ_ReleaseRef(loaded);
    return TRUE;
  }

  OBJ_CancelTimer(hObject, timerId);
  lpcString_t path = pPrefabView2D->_loadPath;
  pPrefabView2D->_loadPath = NULL;
  pPrefabView2D->_loadTimer = 0;
  pPrefabView2D->_asyncRequested = FALSE;
  bool_t succeeded = PrefabView2D_Attach(hObject, loaded);
  if (!succeeded) Con_Error("Failed to load prefab '%s'", path ? path : "");
  PrefabView2D_SendResult(hObject, path, succeeded, TRUE);
  free((void*)path);
  return TRUE;
}

HANDLER(PrefabView2D, Object, Detached)
{
  PrefabView2D_CancelLoad(hObject, pPrefabView2D);
  return FALSE;
}

HANDLER(PrefabView2D, Object, Destroy)
{
  PrefabView2D_CancelLoad(hObject, pPrefabView2D);
  return FALSE;
}
