# Activities and ActivityHost

`ActivityHost` is an exclusive 2D container. It keeps its `Activity` children
and activates one at a time. An active Activity is visible and receives input.
Inactive Activities are hidden. The host starts the child named by
`ActiveActivity`, or otherwise the first child marked `InitiallyActive`, or
the first Activity child.

```xml
<ActivityHost Name="Main" ActiveActivity="Home">
  <Activity Name="Home" InitiallyActive="true">
    <TextBlock Text="Home"/>
  </Activity>
  <Activity Name="Details" Prefab="App/Prefabs/Details.xml"/>
</ActivityHost>
```

## Activation and navigation

Send `ActivityHost.ActivateActivity` with `ActivationPath` set to the name of
an Activity child. `ActivityHost.DeactivateActivity` deactivates the named
child if it is active. `NavigateNext` and `NavigatePrevious` move among the
Activity children in document order. They stop at either end unless
`LoopActivities="true"` is set. Changing `ActiveActivity` has the same effect
as `ActivateActivity`.

```xml
<ActivityHost Name="Main" ActiveActivity="Home">
  <Activity Name="Home"/>
  <Activity Name="Details"/>
  <Activity Name="Help"/>
</ActivityHost>
```

An event trigger on the host can activate a child directly.

```xml
<EventTrigger RoutedEvent="Node.LeftButtonUp">
  <ActivityHost.ActivateActivity ActivationPath="Details"/>
</EventTrigger>
```

An activation changes the Activity status synchronously through `Activating`
and `Active`. Deactivation changes it through `Deactivating` and `Inactive`.
The Activity sends `Activity.Activating`, `Activity.Activated`,
`Activity.Deactivating`, `Activity.Deactivated`, and `Activity.StatusChanged`.
The host sends `ActivityHost.ActivityPrefabAttached` and
`ActivityHost.ActivityPrefabDetached` when it attaches or detaches prefab
content. Each Activity message carries the transition-specific state where
applicable. Host prefab messages carry `ActivityPath` and `Prefab`.

## Prefab content

`Activity.Prefab` names an object that is loaded when the Activity activates.
If loading fails, the host keeps the current Activity active. On successful
deactivation the loaded object is removed by default, so activating the
Activity loads a fresh instance. Set `KeepAlive="true"` to leave prefab
content attached while the Activity is hidden. `ResetHistory="true"` on
`ActivateActivity` or `ApplyActivationAction` detaches and reloads that
Activity's prefab even when it was kept alive.

The current host loads synchronously. `ActivityHost.ActivityPrefabAttached`
and `ActivityHost.ActivityPrefabDetached` report when the content enters or leaves the tree.

## ApplyActivationAction

Use `ApplyActivationAction` inside a `DataTrigger`. It activates its `Path`
while the condition is true, then restores the Activity that was active before
the action ran when the condition becomes false or the trigger detaches.
If no Activity was active beforehand, reverting deactivates the Activity the
action applied. A manual navigation made while the condition remains true is
kept when the trigger later reverts.

```xml
<ActivityHost Name="Main" ActiveActivity="Home">
  <Activity Name="Home"/>
  <Activity Name="Warning"/>
  <Node.Triggers>
    <DataTrigger Condition="{Binding DataContext/ShowWarning}">
      <ApplyActivationAction Path="Warning"/>
    </DataTrigger>
  </Node.Triggers>
</ActivityHost>
```

`Activity.Status` is read-only. Use the host messages or `ActiveActivity` to
change activation. The host retains its children. Activation is immediate
and does not serialize arbitrary Activity property values.
