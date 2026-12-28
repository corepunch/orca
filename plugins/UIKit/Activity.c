#include <UIKit/UIKit.h>
#include <filesystem/filesystem.h>

static struct Activity *
ActivityHost_FindActivity(struct Object *host, lpcString_t path)
{
  if (!host || !path || !*path) return NULL;
  struct Object *target = OBJ_FindByPath(host, path);
  if (target && OBJ_GetParent(target) == host) return GetActivity(target);
  for (struct Object *child = OBJ_GetFirstChild(host); child; child = OBJ_GetNext(child)) {
    if (GetActivity(child) && OBJ_GetName(child) && !strcmp(OBJ_GetName(child), path))
      return GetActivity(child);
  }
  return NULL;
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
                 .ActivityPath = OBJ_GetName(activityObject),
                 .Prefab = activity->Prefab);
  } else {
    _SendMessage(hostObject, ActivityHost, ActivityPrefabDetached,
                 .ActivityPath = OBJ_GetName(activityObject),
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
  _SendMessage(activityObject, Activity, Deactivating);
  Activity_SetVisible(activityObject, FALSE);
  if (!activity->KeepAlive)
    Activity_DetachPrefab(hostObject, activityObject, activity);
  Activity_SetStatus(activityObject, activity, kActivityStatusInactive);
  _SendMessage(activityObject, Activity, Deactivated);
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

static bool_t
ActivityHost_Activate(struct Object *hostObject,
                      struct ActivityHost *host,
                      struct Activity *target,
                      bool_t resetHistory)
{
  if (host->_switching || !target || OBJ_GetParent(ActivityHost_GetObject(target)) != hostObject) return FALSE;
  struct Object *targetObject = ActivityHost_GetObject(target);
  struct Object *prefab = Activity_FindChild(targetObject, target->_prefabID);
  bool_t load = target->Prefab && *target->Prefab && (resetHistory || !prefab);
  if (target == host->_activeActivity && !resetHistory && !load) return TRUE;

  struct Object *freshPrefab = NULL;
  if (load) {
    freshPrefab = FS_LoadObject(target->Prefab);
    if (!freshPrefab) {
      Con_Error("ActivityHost failed to load prefab '%s' for Activity '%s'",
                target->Prefab, OBJ_GetName(targetObject));
      return FALSE;
    }
  }

  host->_switching = TRUE;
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

  if (prefab && resetHistory)
    Activity_DetachPrefab(hostObject, targetObject, target);

  Activity_SetStatus(targetObject, target, kActivityStatusActivating);
  _SendMessage(targetObject, Activity, Activating);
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
  _SendMessage(targetObject, Activity, Activated);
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

HANDLER(Activity, Object, Attached)
{
  struct Object *parent = OBJ_GetParent(hObject);
  struct ActivityHost *host = GetActivityHost(parent);
  if (!host) return FALSE;
  if ((OBJ_GetFlags(parent) & OF_STARTED) && !host->_activeActivity)
    ActivityHost_Activate(parent, host, ActivityHost_FindInitial(parent, host), FALSE);
  Activity_SetVisible(hObject, host->_activeActivity == pActivity);
  return FALSE;
}

HANDLER(Activity, Object, Detached)
{
  struct Object *parent = OBJ_GetParent(hObject);
  struct ActivityHost *host = GetActivityHost(parent);
  if (host && host->_activeActivity == pActivity) {
    host->_activeActivity = NULL;
    Activity_SetStatus(hObject, pActivity, kActivityStatusInactive);
    ActivityHost_SetActiveProperty(parent, host, NULL);
  }
  return FALSE;
}

HANDLER(ActivityHost, Object, Start)
{
  struct Activity *initial = ActivityHost_FindInitial(hObject, pActivityHost);
  if (initial) ActivityHost_Activate(hObject, pActivityHost, initial, FALSE);
  return FALSE;
}

HANDLER(ActivityHost, Object, PropertyChanged)
{
  if (!pPropertyChanged || !pPropertyChanged->Property || pActivityHost->_syncingActive ||
      PROP_GetLongIdentifier(pPropertyChanged->Property) != ID_ActivityHost_ActiveActivity)
    return FALSE;
  if (!(OBJ_GetFlags(hObject) & OF_STARTED)) return FALSE;
  struct Activity *target = ActivityHost_FindActivity(hObject, pActivityHost->ActiveActivity);
  if (!pActivityHost->ActiveActivity || !*pActivityHost->ActiveActivity)
    ActivityHost_Deactivate(hObject, pActivityHost, pActivityHost->_activeActivity);
  else if (!target || !ActivityHost_Activate(hObject, pActivityHost, target, FALSE))
    ActivityHost_SetActiveProperty(hObject, pActivityHost, pActivityHost->_activeActivity);
  return FALSE;
}

HANDLER(ActivityHost, ActivityHost, ActivateActivity)
{
  struct Activity *target = ActivityHost_FindActivity(hObject, pActivateActivity->ActivationPath);
  if (!target) {
    Con_Error("ActivityHost could not resolve Activity '%s'",
              pActivateActivity->ActivationPath ? pActivateActivity->ActivationPath : "(null)");
    return FALSE;
  }
  return ActivityHost_Activate(hObject, pActivityHost, target, pActivateActivity->ResetHistory);
}

HANDLER(ActivityHost, ActivityHost, DeactivateActivity)
{
  struct Activity *target = ActivityHost_FindActivity(hObject, pDeactivateActivity->ActivationPath);
  return ActivityHost_Deactivate(hObject, pActivityHost, target);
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

HANDLER(ApplyActivationAction, Action, Dispatch)
{
  struct Object *sender = pDispatch && pDispatch->Sender ? pDispatch->Sender : hObject;
  struct Object *hostObject = ApplyActivationAction_FindHost(sender);
  if (!hostObject || !pApplyActivationAction->Path || !*pApplyActivationAction->Path) {
    Con_Error("ApplyActivationAction requires an ActivityHost and Path");
    return FALSE;
  }
  struct ActivityHost *host = GetActivityHost(hostObject);
  struct Activity *target = ActivityHost_FindActivity(hostObject, pApplyActivationAction->Path);
  if (!target) {
    Con_Error("ApplyActivationAction could not resolve Activity '%s'", pApplyActivationAction->Path);
    return FALSE;
  }
  if (!GetDataTrigger(OBJ_GetParent(hObject))) {
    Con_Error("ApplyActivationAction requires a DataTrigger");
    return FALSE;
  }
  uint32_t previous = host->_activeActivity ? OBJ_GetUniqueID(ActivityHost_GetObject(host->_activeActivity)) : 0;
  if (!ActivityHost_Activate(hostObject, host, target, pApplyActivationAction->ResetHistory)) return FALSE;
  pApplyActivationAction->_hostID = OBJ_GetUniqueID(hostObject);
  pApplyActivationAction->_previousID = previous;
  pApplyActivationAction->_appliedID = OBJ_GetUniqueID(ActivityHost_GetObject(target));
  return TRUE;
}

HANDLER(ApplyActivationAction, Action, Revert)
{
  struct Object *owner = ApplyActivationAction_FindHost(pRevert->Sender);
  if (!owner || OBJ_GetUniqueID(owner) != pApplyActivationAction->_hostID) return FALSE;
  pApplyActivationAction->_hostID = 0;
  struct ActivityHost *host = GetActivityHost(owner);
  if (!host->_activeActivity ||
      OBJ_GetUniqueID(ActivityHost_GetObject(host->_activeActivity)) != pApplyActivationAction->_appliedID)
    return FALSE;
  struct Object *previousObject = Activity_FindChild(owner, pApplyActivationAction->_previousID);
  struct Activity *previous = GetActivity(previousObject);
  if (previous) ActivityHost_Activate(owner, host, previous, FALSE);
  else ActivityHost_Deactivate(owner, host, host->_activeActivity);
  return FALSE;
}
