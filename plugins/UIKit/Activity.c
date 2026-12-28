#include <UIKit/UIKit.h>
#include <filesystem/filesystem.h>

static struct Activity *
ActivityHost_FindActivity(struct Object *host, lpcString_t path)
{
  if (!host || !path || !*path) return NULL;
  struct Object *target = OBJ_FindByPath(host, path);
  if (target && OBJ_GetParent(target) == host && GetActivity(target)) return GetActivity(target);
  for (struct Object *child = OBJ_GetFirstChild(host); child; child = OBJ_GetNext(child)) {
    if (GetActivity(child) && OBJ_GetName(child) && !strcmp(OBJ_GetName(child), path))
      return GetActivity(child);
  }
  return NULL;
}

static struct Activity *
ActivityHost_FindActivityPath(struct Object *host, lpcString_t path)
{
  struct Object *target = host && path && *path ? OBJ_FindByPath(host, path) : NULL;
  if (!target) return ActivityHost_FindActivity(host, path);
  for (struct Object *parent = OBJ_GetParent(target); parent; parent = OBJ_GetParent(parent))
    if (parent == host) return GetActivity(target);
  return NULL;
}

static struct Object *
ActivityHost_FindOwner(struct Object *activityObject)
{
  struct Object *hostObject = OBJ_GetParent(activityObject);
  return GetActivityHost(hostObject) ? hostObject : NULL;
}

static struct Object *
ActivityHost_GetObject(struct Activity *activity)
{
  return activity ? CMP_GetObject(activity) : NULL;
}

// IDs avoid retaining removed children or a trigger's own host.
static struct Object *
Activity_FindChild(struct Object *parent, uint32_t id)
{
  if (id) FOR_EACH_OBJECT(child, parent)
    if (OBJ_GetUniqueID(child) == id) return child;
  return NULL;
}

static struct Object *
Activity_FindDescendant(struct Object *parent, uint32_t id)
{
  if (!parent || !id) return NULL;
  if (OBJ_GetUniqueID(parent) == id) return parent;
  FOR_EACH_OBJECT(child, parent) {
    struct Object *found = Activity_FindDescendant(child, id);
    if (found) return found;
  }
  return NULL;
}

static void
Activity_SetVisible(struct Object *object, bool_t visible)
{
  if (GetNode(object)->Visible != visible)
    PROP_SetValue(OBJ_FindLongProperty(object, ID_Node_Visible), &visible);
}

static void
Activity_SetStatus(struct Object *object, struct Activity *activity, enum ActivityStatus status)
{
  if (activity->Status == status) return;
  enum ActivityStatus previous = activity->Status;
  PROP_SetValue(OBJ_FindLongProperty(object, ID_Activity_Status), &status);
  _SendMessage(object, Activity, StatusChanged,
               .ActivityName = OBJ_GetName(object),
               .PreviousStatus = previous,
               .Status = status);
}

static void
ActivityHost_PrefabMessage(struct Object *hostObject,
                           struct Object *activityObject,
                           struct Activity *activity,
                           bool_t attached)
{
  if (!activity->Prefab || !*activity->Prefab) return;
  if (attached) {
    _SendMessage(hostObject, ActivityHost, ActivityPrefabAttached,
                 .ActivityPath = OBJ_GetName(activityObject), .ActivityName = OBJ_GetName(activityObject),
                 .Prefab = activity->Prefab);
  } else {
    _SendMessage(hostObject, ActivityHost, ActivityPrefabDetached,
                 .ActivityPath = OBJ_GetName(activityObject), .ActivityName = OBJ_GetName(activityObject),
                 .Prefab = activity->Prefab);
  }
}

static void
Activity_DetachPrefab(struct Object *hostObject,
                      struct Object *activityObject,
                      struct Activity *activity)
{
  struct Object *prefab = Activity_FindChild(activityObject, activity->_prefabID);
  activity->_prefabID = 0;
  if (!prefab) return;
  OBJ_RemoveFromParent(prefab);
  ActivityHost_PrefabMessage(hostObject, activityObject, activity, FALSE);
}

static void
Activity_Deactivate(struct Object *hostObject,
                    struct Object *activityObject,
                    struct Activity *activity)
{
  if (activity->Status == kActivityStatusInactive) return;
  Activity_SetStatus(activityObject, activity, kActivityStatusDeactivating);
  _SendMessage(activityObject, Activity, Deactivating,
               .ActivityName = OBJ_GetName(activityObject));
  Activity_SetVisible(activityObject, FALSE);
  if (!activity->KeepAlive)
    Activity_DetachPrefab(hostObject, activityObject, activity);
  Activity_SetStatus(activityObject, activity, kActivityStatusInactive);
  _SendMessage(activityObject, Activity, Deactivated,
               .ActivityName = OBJ_GetName(activityObject));
}

static void
ActivityHost_SetActiveProperty(struct Object *hostObject,
                               struct ActivityHost *host,
                               struct Activity *activity)
{
  lpcString_t name = activity ? OBJ_GetName(ActivityHost_GetObject(activity)) : "";
  struct Property *property = OBJ_FindLongProperty(hostObject, ID_ActivityHost_ActiveActivity);
  if (!property) return;
  host->_syncingActive = TRUE;
  PROP_SetValue(property, &name);
  host->_syncingActive = FALSE;
}

static void
Activity_CancelLoad(struct Object *object, struct Activity *activity)
{
  if (!activity || !activity->_loadTimer) return;
  OBJ_CancelTimer(object, activity->_loadTimer);
  activity->_loadTimer = 0;
  FS_CancelSceneLoad(activity->_load);
  activity->_load = NULL;
  bool_t loading = FALSE;
  PROP_SetValue(OBJ_FindLongProperty(object, ID_Activity_IsLoading), &loading);
}

static void
ActivityHost_CancelLoads(struct Object *host, struct Activity *except)
{
  FOR_EACH_OBJECT(child, host) {
    struct Activity *activity = GetActivity(child);
    if (activity != except) Activity_CancelLoad(child, activity);
  }
}

static void
Activity_LoadFailed(struct Object *hostObject, struct Object *object, struct Activity *activity)
{
  struct ActivityHost *host = GetActivityHost(hostObject);
  ActivityHost_SetActiveProperty(hostObject, host, host->_activeActivity);
  _SendMessage(hostObject, ActivityHost, ActivityPrefabLoadFailed,
               .ActivityName = OBJ_GetName(object), .ActivityPath = OBJ_GetName(object),
               .Prefab = activity->Prefab);
}

static bool_t
Activity_BeginLoad(struct Object *hostObject, struct Object *object, struct Activity *activity)
{
  activity->_load = FS_BeginSceneLoad(activity->Prefab);
  if (activity->_load) activity->_loadTimer = OBJ_SetTimer(object, 8);
  if (activity->_loadTimer <= 0) {
    FS_CancelSceneLoad(activity->_load);
    activity->_load = NULL;
    activity->_loadTimer = 0;
    Activity_LoadFailed(hostObject, object, activity);
    return FALSE;
  }
  struct ActivityHost *host = GetActivityHost(hostObject);
  ActivityHost_SetActiveProperty(hostObject, host, host->_activeActivity);
  bool_t loading = TRUE;
  PROP_SetValue(OBJ_FindLongProperty(object, ID_Activity_IsLoading), &loading);
  return TRUE;
}

static bool_t
ActivityHost_Install(struct Object *hostObject, struct ActivityHost *host, struct Activity *target,
                     bool_t resetHistory, struct Object *freshPrefab)
{
  struct Object *targetObject = ActivityHost_GetObject(target);
  host->_switching = TRUE;
  if (!host->Parallel) {
    struct Activity *previous = host->_activeActivity;
    if (previous) {
      struct Object *previousObject = ActivityHost_GetObject(previous);
      Activity_Deactivate(hostObject, previousObject, previous);
      host->_activeActivity = NULL;
    }

    for (struct Object *child = OBJ_GetFirstChild(hostObject); child; child = OBJ_GetNext(child)) {
      struct Activity *activity = GetActivity(child);
      if (!activity || activity == target) continue;
      if (activity->Status != kActivityStatusInactive)
        Activity_Deactivate(hostObject, child, activity);
      else
        Activity_SetVisible(child, FALSE);
    }
  }

  if (target->_prefabID && resetHistory)
    Activity_DetachPrefab(hostObject, targetObject, target);

  Activity_SetStatus(targetObject, target, kActivityStatusActivating);
  _SendMessage(targetObject, Activity, Activating,
               .ActivityName = OBJ_GetName(targetObject));
  if (freshPrefab) {
    target->_prefabID = OBJ_GetUniqueID(freshPrefab);
    OBJ_AddChild(targetObject, freshPrefab);
    OBJ_ReleaseRef(freshPrefab);
    ActivityHost_PrefabMessage(hostObject, targetObject, target, TRUE);
  }
  Activity_SetVisible(targetObject, TRUE);
  Activity_SetStatus(targetObject, target, kActivityStatusActive);
  host->_activeActivity = target;
  ActivityHost_SetActiveProperty(hostObject, host, target);
  host->_switching = FALSE;
  _SendMessage(targetObject, Activity, Activated,
               .ActivityName = OBJ_GetName(targetObject));
  return TRUE;
}

static bool_t
ActivityHost_Activate(struct Object *hostObject,
                      struct ActivityHost *host,
                      struct Activity *target,
                      bool_t resetHistory)
{
  if (host->_switching || !target || OBJ_GetParent(ActivityHost_GetObject(target)) != hostObject) return FALSE;
  struct Object *targetObject = ActivityHost_GetObject(target);
  if (!host->Parallel) ActivityHost_CancelLoads(hostObject, target);
  if (target->_loadTimer && !resetHistory) return TRUE;
  Activity_CancelLoad(targetObject, target);
  struct Object *prefab = Activity_FindChild(targetObject, target->_prefabID);
  bool_t load = target->Prefab && *target->Prefab && (resetHistory || !prefab);
  if (host->Parallel && target->Status == kActivityStatusActive && !resetHistory && !load) {
    host->_activeActivity = target;
    ActivityHost_SetActiveProperty(hostObject, host, target);
    return TRUE;
  }
  if (target == host->_activeActivity && !resetHistory && !load) return TRUE;

  struct Object *freshPrefab = NULL;
  if (load) {
    if (target->LoadAsync) return Activity_BeginLoad(hostObject, targetObject, target);
    freshPrefab = FS_LoadObject(target->Prefab);
    if (!freshPrefab) {
      Activity_LoadFailed(hostObject, targetObject, target);
      Con_Error("ActivityHost failed to load prefab '%s' for Activity '%s'",
                target->Prefab, OBJ_GetName(targetObject));
      return FALSE;
    }
  }

  return ActivityHost_Install(hostObject, host, target, resetHistory, freshPrefab);
}

// Keep only IDs across activation. Prefab teardown can remove any node in the path.
struct ActivationUndo {
  struct ActivationUndo *next;
  uint32_t host, applied, previous;
  bool_t wasActive;
};

static bool_t
ActivityHost_ActivatePath(struct Object *root, struct Activity *target, bool_t resetHistory,
                          struct ActivationUndo **undo)
{
  struct Object *targetObject = ActivityHost_GetObject(target);
  struct Object *owner = ActivityHost_FindOwner(targetObject);
  struct ActivityHost *host = GetActivityHost(owner);
  if (!host) return FALSE;
  if (owner != root) {
    struct Object *container = OBJ_GetParent(owner);
    while (container && container != root && !GetActivity(container))
      container = OBJ_GetParent(container);
    if (!container) return FALSE;
    if (container != root && !ActivityHost_ActivatePath(root, GetActivity(container), FALSE, undo))
      return FALSE;
  }
  if (undo) {
    struct ActivationUndo *entry = malloc(sizeof(*entry));
    if (!entry) return FALSE;
    *entry = (struct ActivationUndo){
      .next = *undo, .host = OBJ_GetUniqueID(owner), .applied = OBJ_GetUniqueID(targetObject),
      .previous = host->_activeActivity ? OBJ_GetUniqueID(ActivityHost_GetObject(host->_activeActivity)) : 0,
      .wasActive = target->Status == kActivityStatusActive
    };
    *undo = entry;
  }
  return ActivityHost_Activate(owner, host, target, resetHistory);
}

static bool_t
ActivityHost_DeactivatePath(struct Activity *target)
{
  if (!target) return FALSE;
  struct Object *targetObject = ActivityHost_GetObject(target);
  struct Object *hostObject = ActivityHost_FindOwner(targetObject);
  if (!hostObject) return FALSE;
  struct ActivityHost *host = GetActivityHost(hostObject);
  if (!host || host->_switching) return FALSE;
  if (target->_loadTimer) {
    Activity_CancelLoad(targetObject, target);
    if (target->Status == kActivityStatusInactive) return TRUE;
  }
  if (!host->Parallel && target != host->_activeActivity) return FALSE;
  if (target->Status == kActivityStatusInactive) return FALSE;
  host->_switching = TRUE;
  Activity_Deactivate(hostObject, targetObject, target);
  if (host->_activeActivity == target) {
    host->_activeActivity = NULL;
    for (struct Object *child = OBJ_GetFirstChild(hostObject); child; child = OBJ_GetNext(child)) {
      struct Activity *candidate = GetActivity(child);
      if (candidate && candidate->Status == kActivityStatusActive) {
        host->_activeActivity = candidate;
        break;
      }
    }
  }
  ActivityHost_SetActiveProperty(hostObject, host, host->_activeActivity);
  host->_switching = FALSE;
  return TRUE;
}

static bool_t
ActivityHost_Deactivate(struct Object *hostObject,
                        struct ActivityHost *host,
                        struct Activity *target)
{
  if (host->_switching || !target || target != host->_activeActivity) return FALSE;
  host->_switching = TRUE;
  Activity_Deactivate(hostObject, ActivityHost_GetObject(target), target);
  host->_activeActivity = NULL;
  ActivityHost_SetActiveProperty(hostObject, host, NULL);
  host->_switching = FALSE;
  return TRUE;
}

static struct Activity *
ActivityHost_FindInitial(struct Object *hostObject, struct ActivityHost *host)
{
  if (host->ActiveActivity && *host->ActiveActivity) {
    struct Activity *selected = ActivityHost_FindActivity(hostObject, host->ActiveActivity);
    if (selected) return selected;
  }
  struct Activity *first = NULL;
  for (struct Object *child = OBJ_GetFirstChild(hostObject); child; child = OBJ_GetNext(child)) {
    struct Activity *activity = GetActivity(child);
    if (!activity) continue;
    if (!first) first = activity;
    if (activity->InitiallyActive) return activity;
  }
  return first;
}

static void
ActivityHost_ActivateInitial(struct Object *hostObject, struct ActivityHost *host)
{
  if (!host->Parallel) {
    struct Activity *initial = ActivityHost_FindInitial(hostObject, host);
    if (initial) ActivityHost_Activate(hostObject, host, initial, FALSE);
    return;
  }
  struct Activity *selected = host->ActiveActivity && *host->ActiveActivity
    ? ActivityHost_FindActivity(hostObject, host->ActiveActivity) : NULL;
  bool_t foundInitial = FALSE;
  FOR_EACH_OBJECT(child, hostObject) {
    struct Activity *activity = GetActivity(child);
    if (!activity || !activity->InitiallyActive || activity == selected) continue;
    foundInitial = TRUE;
    ActivityHost_Activate(hostObject, host, activity, FALSE);
  }
  if (!foundInitial && !selected) selected = ActivityHost_FindInitial(hostObject, host);
  if (selected) ActivityHost_Activate(hostObject, host, selected, FALSE);
}

static bool_t
ActivityHost_Navigate(struct Object *hostObject, struct ActivityHost *host, int direction)
{
  struct Activity *first = NULL, *last = NULL, *next = NULL, *previous = NULL;
  bool_t foundCurrent = FALSE;
  for (struct Object *child = OBJ_GetFirstChild(hostObject); child; child = OBJ_GetNext(child)) {
    struct Activity *activity = GetActivity(child);
    if (!activity) continue;
    if (!first) first = activity;
    if (foundCurrent && !next) next = activity;
    if (activity == host->_activeActivity) {
      foundCurrent = TRUE;
      continue;
    }
    if (!foundCurrent) previous = activity;
    last = activity;
  }
  if (!first) return FALSE;
  struct Activity *target = NULL;
  if (direction > 0) {
    target = host->_activeActivity ? next : first;
    if (!target && host->LoopActivities) target = first;
  } else {
    target = host->_activeActivity ? previous : last;
    if (!target && host->LoopActivities) target = last;
  }
  return target ? ActivityHost_Activate(hostObject, host, target, FALSE) : FALSE;
}

HANDLER(Activity, Object, Timer)
{
  if (!pTimer || pTimer->timerId != pActivity->_loadTimer || !pActivity->_load) return FALSE;
  // Building the scene can dispatch messages recursively, including cancellation.
  struct SceneLoad *load = pActivity->_load;
  pActivity->_load = NULL;
  struct Object *prefab = NULL;
  if (!FS_PollSceneLoad(load, &prefab)) {
    pActivity->_load = load;
    return TRUE;
  }
  if (pTimer->timerId != pActivity->_loadTimer) {
    if (prefab) OBJ_ReleaseRef(prefab);
    return TRUE;
  }
  Activity_CancelLoad(hObject, pActivity);
  struct Object *owner = ActivityHost_FindOwner(hObject);
  struct ActivityHost *host = GetActivityHost(owner);
  if (!host || pActivity->_loadTimer) {
    if (prefab) OBJ_ReleaseRef(prefab);
  } else if (prefab) {
    ActivityHost_Install(owner, host, pActivity, TRUE, prefab);
  } else {
    Activity_LoadFailed(owner, hObject, pActivity);
  }
  return TRUE;
}

HANDLER(Activity, Object, Destroy)
{
  if (pActivity->_loadTimer) OBJ_CancelTimer(hObject, pActivity->_loadTimer);
  FS_CancelSceneLoad(pActivity->_load);
  pActivity->_load = NULL;
  return FALSE;
}

HANDLER(Activity, Object, PropertyChanged)
{
  if (pActivity->_loadTimer && pPropertyChanged && pPropertyChanged->Property &&
      PROP_GetLongIdentifier(pPropertyChanged->Property) == ID_Activity_Prefab) {
    Activity_CancelLoad(hObject, pActivity);
    struct Object *owner = ActivityHost_FindOwner(hObject);
    if (owner && pActivity->Prefab && *pActivity->Prefab)
      ActivityHost_Activate(owner, GetActivityHost(owner), pActivity, TRUE);
  }
  return FALSE;
}

HANDLER(Activity, Object, Attached)
{
  struct Object *parent = OBJ_GetParent(hObject);
  struct ActivityHost *host = GetActivityHost(parent);
  if (!host) return FALSE;
  if (OBJ_GetFlags(parent) & OF_STARTED) {
    if (host->Parallel && pActivity->InitiallyActive)
      ActivityHost_Activate(parent, host, pActivity, FALSE);
    else if (!host->_activeActivity)
      ActivityHost_Activate(parent, host, ActivityHost_FindInitial(parent, host), FALSE);
  }
  Activity_SetVisible(hObject, pActivity->Status == kActivityStatusActive);
  return FALSE;
}

HANDLER(Activity, Object, Detached)
{
  Activity_CancelLoad(hObject, pActivity);
  struct Object *parent = OBJ_GetParent(hObject);
  if (GetActivityHost(parent) && pActivity->Status == kActivityStatusActive)
    ActivityHost_DeactivatePath(pActivity);
  return FALSE;
}

HANDLER(ActivityHost, Object, Detached)
{
  ActivityHost_CancelLoads(hObject, NULL);
  return FALSE;
}

HANDLER(ActivityHost, Object, Start)
{
  ActivityHost_ActivateInitial(hObject, pActivityHost);
  return FALSE;
}

HANDLER(ActivityHost, Object, PropertyChanged)
{
  if (!pPropertyChanged || !pPropertyChanged->Property || pActivityHost->_syncingActive ||
      PROP_GetLongIdentifier(pPropertyChanged->Property) != ID_ActivityHost_ActiveActivity)
    return FALSE;
  if (!(OBJ_GetFlags(hObject) & OF_STARTED)) return FALSE;
  struct Activity *target = ActivityHost_FindActivity(hObject, pActivityHost->ActiveActivity);
  if (!pActivityHost->ActiveActivity || !*pActivityHost->ActiveActivity) {
    ActivityHost_CancelLoads(hObject, NULL);
    if (pActivityHost->Parallel) {
      for (struct Object *child = OBJ_GetFirstChild(hObject); child; child = OBJ_GetNext(child))
        ActivityHost_DeactivatePath(GetActivity(child));
    } else ActivityHost_Deactivate(hObject, pActivityHost, pActivityHost->_activeActivity);
  } else if (!target || !ActivityHost_ActivatePath(hObject, target, FALSE, NULL))
    ActivityHost_SetActiveProperty(hObject, pActivityHost, pActivityHost->_activeActivity);
  return FALSE;
}

HANDLER(ActivityHost, ActivityHost, ActivateActivity)
{
  struct Activity *target = ActivityHost_FindActivityPath(hObject, pActivateActivity->ActivationPath);
  if (!target) {
    Con_Error("ActivityHost could not resolve Activity '%s'",
              pActivateActivity->ActivationPath ? pActivateActivity->ActivationPath : "(null)");
    return FALSE;
  }
  return ActivityHost_ActivatePath(hObject, target, pActivateActivity->ResetHistory, NULL);
}

HANDLER(ActivityHost, ActivityHost, DeactivateActivity)
{
  struct Activity *target = ActivityHost_FindActivityPath(hObject, pDeactivateActivity->ActivationPath);
  return target ? ActivityHost_DeactivatePath(target) : FALSE;
}

HANDLER(ActivityHost, ActivityHost, NavigateNext)
{
  return ActivityHost_Navigate(hObject, pActivityHost, 1);
}

HANDLER(ActivityHost, ActivityHost, NavigatePrevious)
{
  return ActivityHost_Navigate(hObject, pActivityHost, -1);
}

static struct Object *
ApplyActivationAction_FindHost(struct Object *sender)
{
  for (struct Object *object = sender; object; object = OBJ_GetParent(object))
    if (GetActivityHost(object)) return object;
  return NULL;
}

static struct Object *
ApplyActivationAction_FindHostID(struct Object *sender, uint32_t id)
{
  for (struct Object *object = sender; object; object = OBJ_GetParent(object))
    if (GetActivityHost(object) && OBJ_GetUniqueID(object) == id) return object;
  return NULL;
}

HANDLER(ApplyActivationAction, Action, Dispatch)
{
  struct Object *sender = pDispatch && pDispatch->Sender ? pDispatch->Sender : hObject;
  struct Object *hostObject = ApplyActivationAction_FindHost(sender);
  if (!hostObject || !pApplyActivationAction->Path || !*pApplyActivationAction->Path) {
    Con_Error("ApplyActivationAction requires an ActivityHost and Path");
    return FALSE;
  }
  struct Activity *target = ActivityHost_FindActivityPath(hostObject, pApplyActivationAction->Path);
  if (!target) {
    Con_Error("ApplyActivationAction could not resolve Activity '%s'", pApplyActivationAction->Path);
    return FALSE;
  }
  if (!GetDataTrigger(OBJ_GetParent(hObject))) {
    Con_Error("ApplyActivationAction requires a DataTrigger");
    return FALSE;
  }
  if (pApplyActivationAction->_undo) return FALSE;
  struct ActivationUndo *undo = NULL;
  bool_t success = ActivityHost_ActivatePath(hostObject, target, pApplyActivationAction->ResetHistory, &undo);
  pApplyActivationAction->_hostID = OBJ_GetUniqueID(hostObject);
  pApplyActivationAction->_undo = undo;
  if (!success) _SendMessage(hObject, Action, Revert, .Sender = sender);
  return success;
}

static void
Activity_RestoreSelection(struct Object *root, struct ActivationUndo *entry)
{
  struct Object *owner = Activity_FindDescendant(root, entry->host);
  struct ActivityHost *host = GetActivityHost(owner);
  if (!host) return;
  struct Object *object = Activity_FindChild(owner, entry->applied);
  struct Activity *applied = GetActivity(object);
  if (!applied) return;
  if (applied->_loadTimer) Activity_CancelLoad(object, applied);
  if (applied->Status != kActivityStatusActive) return;
  bool_t selected = host->_activeActivity == applied;
  if (!host->Parallel && !selected) return;
  struct Activity *previous = GetActivity(Activity_FindChild(owner, entry->previous));
  if (host->Parallel) {
    if (!entry->wasActive) ActivityHost_DeactivatePath(applied);
    if (selected && previous && previous->Status == kActivityStatusActive)
      ActivityHost_Activate(owner, host, previous, FALSE);
  } else if (previous) {
    ActivityHost_Activate(owner, host, previous, FALSE);
  } else {
    ActivityHost_DeactivatePath(applied);
  }
}

static void
Activity_ReleaseUndo(struct ApplyActivationAction *action, struct Object *root)
{
  struct ActivationUndo *entry = action->_undo;
  action->_undo = NULL;
  action->_hostID = 0;
  while (entry) {
    struct ActivationUndo *next = entry->next;
    if (root) Activity_RestoreSelection(root, entry);
    free(entry);
    entry = next;
  }
}

HANDLER(ApplyActivationAction, Action, Revert)
{
  struct Object *owner = ApplyActivationAction_FindHostID(pRevert->Sender, pApplyActivationAction->_hostID);
  Activity_ReleaseUndo(pApplyActivationAction, owner);
  return FALSE;
}

HANDLER(ApplyActivationAction, Object, Destroy)
{
  Activity_ReleaseUndo(pApplyActivationAction, NULL);
  return FALSE;
}
