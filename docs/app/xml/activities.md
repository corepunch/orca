# Activities and ActivityHost

`ActivityHost` is an exclusive 2D container by default. It keeps its `Activity`
children and activates one at a time. An active Activity is visible and
receives input. Inactive Activities are hidden. The host starts the child
named by `ActiveActivity`, or otherwise the first child marked
`InitiallyActive`, or the first Activity child.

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

Paths can pass through child Activities and nested ActivityHosts. Each
containing Activity is activated before the target in the nested host. For
example, `Settings/Overlay/Help` reaches `Help` inside the `Overlay` host
inside the `Settings` Activity.

```xml
<ActivityHost Name="Main" ActiveActivity="Home">
  <Activity Name="Home"/>
  <Activity Name="Details"/>
  <Activity Name="Help"/>
</ActivityHost>
```

Set `Parallel="true"` to keep multiple direct child Activities active. Every
child marked `InitiallyActive` starts active. If no child is marked and no
explicit selection is given, the first Activity starts active. Activating one child leaves the others active, and
`DeactivateActivity` hides only the named child. `ActiveActivity` names the
most recently activated direct child and serves as the navigation cursor.
`NavigateNext` and `NavigatePrevious` select another child without deactivating
the current ones. Clearing `ActiveActivity` deactivates all direct children.

```xml
<ActivityHost Name="Panels" Parallel="true" ActiveActivity="Main">
  <Activity Name="Main" InitiallyActive="true"/>
  <Activity Name="Inspector" InitiallyActive="true"/>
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
Lifecycle messages carry `ActivityName`. `StatusChanged` carries
`ActivityName`, `PreviousStatus`, and `Status`; status is updated before the
message is sent. The host sends `ActivityHost.ActivityPrefabAttached` and
`ActivityHost.ActivityPrefabDetached` when it attaches or detaches prefab
content. These messages carry `ActivityName` and `Prefab`.

## Prefab content

`Activity.Prefab` names an object that is loaded when the Activity activates.
If loading fails, the host keeps the current Activity active. On successful
deactivation the loaded object is removed by default, so activating the
Activity loads a fresh instance. Set `KeepAlive="true"` to leave prefab
content attached while the Activity is hidden. `ResetHistory="true"` on
`ActivateActivity` or `ApplyActivationAction` detaches and reloads that
Activity's prefab even when it was kept alive.

## Background loading

Loading is synchronous by default. Set `LoadAsync="true"` on an Activity
to keep the current content visible and interactive while its replacement
loads. For example, activating `Details` below leaves `Home` visible until
the prefab is ready.

```xml
<ActivityHost Name="Main" ActiveActivity="Home">
  <Activity Name="Home"/>
  <Activity Name="Details" Prefab="App/Prefabs/Details.xml" LoadAsync="true"/>
</ActivityHost>
```

`Activity.IsLoading` is true while the request is pending. A worker reads
disk content and parses XML. The engine resolves paths and package entries,
creates objects and runs bindings. A packaged resource may require the engine
to read its bytes before handing them to the worker. Use an XML scene path,
an extensionless XML name or an entry in an XML library.

`ActivityHost.ActivityPrefabAttached` and `ActivityPrefabDetached` report
when content enters or leaves the tree. `ActivityHost.ActivityPrefabLoadFailed`
carries `ActivityName`, `ActivityPath`, and `Prefab`. A failed request leaves
the previous Activity active. Deactivating or removing a loading Activity
cancels its request. An exclusive host also cancels a pending activation when
another child is chosen. A parallel host can have several requests in flight.

## ApplyActivationAction

Use `ApplyActivationAction` inside a `DataTrigger`. It activates its `Path`
while the condition is true, then restores the Activity that was active before
the action ran when the condition becomes false or the trigger detaches.
If no Activity was active beforehand, reverting deactivates the Activity the
action applied. In parallel mode it deactivates only the Activity it applied
and restores the previously selected Activity. Other active children stay
active. When the path crosses nested hosts, the action restores their
selections from the innermost host outward. Reverting during a load cancels
the pending request. A manual selection made in the meantime is preserved.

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
change activation. The host retains its children. It does not serialize
arbitrary Activity property values.
