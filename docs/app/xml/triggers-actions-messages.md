# Triggers, Actions, and Message Types

Orca's trigger/action system lets you wire UI behaviour — show/hide elements, dispatch messages, navigate screens — entirely in XML, without any Lua controller code. The core idea mirrors WPF's trigger model and NextStep's responder chain: **triggers** watch for conditions, and when met they fire **actions** against targets.

---

## Concepts

| Term | Role |
|---|---|
| **Trigger** | Watches for a condition (an event, a property change, object attachment) and fires when it is met |
| **Action** | Executes when a trigger fires — hides a node, sends a message, sets a property |
| **`Node.Triggers`** | An array property on every node that holds that node's trigger list |
| **Routed event** | A typed UI event (mouse, keyboard, custom) that bubbles up the object tree |

Put triggers in the `Node.Triggers` array and actions inside each trigger.
Screens and popups can also declare `<Node.Triggers>` as an attached property.

---

## Form bindings

Define the draft's data layout in a schema, independently of its controls:

```xml
<Schema>
  <Entity Name="ProfileDraft">
    <Column Name="DisplayName" Type="string"/>
    <Column Name="Email" Type="string"/>
    <Column Name="OptIn" Type="bool"/>
  </Entity>
</Schema>
```

Place a draft record in the form's `DataContext`, directly or through a managed
XML datasource. Author application scenes in XML; descendants inherit the
nearest context:

```xml
<StackView>
  <Input Text="{Binding DataContext/DisplayName, Mode=TwoWay}"/>
  <Input Type="Email" Text="{Binding DataContext/Email, Mode=TwoWay}"/>
  <CheckBox Text="Send me updates" IsChecked="{Binding DataContext/OptIn, Mode=TwoWay}"/>
  <TextBlock Text="{Binding DataContext/DisplayName}"/>
</StackView>
```

Options apply only when the binding is a property's whole value; a binding
inside a calculation is always forward-only. The equivalent explicit form is a
`Binding` child node, which serialization also writes:

```xml
<Input>
  <Binding Target="TextRun.Text" Mode="TwoWay" Expression="DataContext/Email"/>
</Input>
```

| Mode | Behavior |
|---|---|
| `OneWay` | Default for a binding. Reads the model; control edits do not write back. |
| `TwoWay` | Initializes the control from the model, then writes actual control edits back. |
| `OneWayToSource` | Writes control changes without reading the model or transferring the control's initial default. |
| `Expression` | Evaluates a forward-only program, including calculations and concatenation. |

Writable modes require one property path and matching source/target types.
They reject computed reverse expressions, read-only properties and arrays.
Use string draft fields for text entry; perform numeric parsing and domain
validation in the validation/save layer. Password controls bind the underlying
value while masking its display. Native text, clear and checkbox operations
all use the property system, so controllers do not copy values from controls.

Replacing `DataContext`, overriding it on a subtree, or reparenting a form
re-resolves the path. Synchronization waits if its context is unavailable;
edits made without a context are not queued into a later model. A missing field
in the nearest context cannot write into a more distant context. Forward
initialization and refresh are guarded against feedback into the source.

`Enabled=false` disables a binding. See
[selection controls](../../selection-controls.md) for checkbox, switch and
radio-group binding/event semantics, and
[the complete sample](../../../apps/MvvmForms/README.md)
for separate schema, initial data, view, controller and committed snapshot.

Use an explicit expression binding for calculations, formatting and enum-name
comparisons, rather than putting an unmarked formula in a text attribute:

```xml
<TextBlock>
  <Binding Target="Text" Mode="Expression"
           Expression='IF(EQUAL({DataContext/State}, "INVALID_SNA"), "---", STRING(ROUND({DataContext/Speed})))'/>
</TextBlock>
```

`EQUAL` compares two strings by their contents (null text is empty), or compares
numeric arguments with the existing numeric tolerance. A string and a number
are unequal without coercion; convert explicitly with `STRING` or `FLOAT` when
needed. This also lets enum comparisons resolve after a view acquires its
inherited data context.
`CLAMP(minimum, maximum, value)` bounds a numeric input.

## Trigger types

All triggers accept `Enabled` and `Condition`. Both default to true. A binding
on a trigger reads properties and data from the node that owns `Node.Triggers`.
Action paths start at that node, even when the event originated on a descendant.

### `MessageTrigger` — match a message and its arguments

`Message` accepts a dotted message name from any loaded module.
`MessageSource` defaults to `.`, the trigger host. To receive routed messages
from any descendant, use `MessageSource=""`. A path such as `Command` selects
one originating node. Use `Argument` and `Equals` together to compare one reflected string, number, boolean or enum field.
Missing fields and mismatched values skip the trigger.

```xml
<Node2D>
  <Node.Triggers>
    <MessageTrigger Message="Input.Submit" MessageSource="Command"
                    Argument="Text" Equals="open" SetMessageHandled="false">
      <Setter Target="Panel" Property="Visible" Value="true"/>
    </MessageTrigger>
  </Node.Triggers>
  <Input Name="Command"/>
  <Node2D Name="Panel" Visible="false"/>
</Node2D>
```

For several comparisons, put `MessageCondition` objects in
`MessageTrigger.Conditions`. `ConditionMode="All"` requires every comparison
to pass. `ConditionMode="Any"` requires at least one. A top-level `Argument`
and `Equals` pair participates as another equality comparison. For example,
this trigger fires when a range crosses 50 from below.

```xml
<MessageTrigger Message="Range.ValueChanged" ConditionMode="All">
  <MessageTrigger.Conditions>
    <MessageCondition Argument="OldValue" Comparison="LessThan" Value="50"/>
    <MessageCondition Argument="Value" Comparison="GreaterThanOrEqual" Value="50"/>
  </MessageTrigger.Conditions>
  <Setter Property="Opacity" Value="1"/>
</MessageTrigger>
```

`Equal` is the default. Strings support `Equal` and `NotEqual`. Numeric
fields also support `LessThan`, `LessThanOrEqual`, `GreaterThan` and
`GreaterThanOrEqual`. A missing field or invalid number fails its comparison,
including `NotEqual`. An empty list without a shorthand filter matches any payload.

By default a matching message trigger stops propagation after the current node.
Set `SetMessageHandled="false"` to let the message continue if no other handler
claims it. Matching triggers on the same node run in declaration order. Actions
also run in order, even when an earlier action handled its own message.

### `EventTrigger` — react to a routed event

Fires when the named event reaches the node.

```xml
<TextBlock Name="OpenButton" Text="Open Settings">
  <Node.Triggers>
    <EventTrigger RoutedEvent="Node.LeftButtonUp">
      <Screen.ShowModal Path="MyApp/Screens/SettingsPopup"/>
    </EventTrigger>
  </Node.Triggers>
</TextBlock>
```

`RoutedEvent` is a dotted name: `Category.EventName`. Common values:

| Value | When |
|---|---|
| `Node.LeftButtonUp` | Left mouse / touch released |
| `Node.RightButtonUp` | Right mouse released |
| `Node.LeftButtonDown` | Left mouse / touch pressed |
| `Node.KeyDown` | Key pressed while node has focus |
| `Node.ScrollWheel` | Scroll wheel |
| `Input.Submit` | User submits an `<Input>` (Enter key or submit button) |

### `OnPropertyChangedTrigger` — react to a property value change

Fires whenever the named property changes. Use `SourceNode` to watch another
node. By default Orca ignores the initial value and reports repeated writes.
Set `IgnoreInitialValue="false"` to fire when the observer first resolves
the property. Set `IgnoreIdenticalValue="true"` to require a value change.

```xml
<Node2D Name="Panel">
  <Node.Triggers>
    <OnPropertyChangedTrigger Property="Visible">
      <HideAction Path="../Overlay"/>
    </OnPropertyChangedTrigger>
  </Node.Triggers>
</Node2D>
```

With `SourceNode` to watch a sibling:

```xml
<OnPropertyChangedTrigger SourceNode="../StatusLabel" Property="Text">
  <HideAction Path="../LoadingSpinner"/>
</OnPropertyChangedTrigger>
```

### `OnAttachedTrigger` — run once when attached to the tree

Fires immediately when the object is added to the live scene. Useful for one-shot initialisation that can't be done with static property values.

```xml
<Node2D Name="Banner">
  <Node.Triggers>
    <OnAttachedTrigger>
      <HideAction Path="."/>
    </OnAttachedTrigger>
  </Node.Triggers>
</Node2D>
```

### `OnTimerTrigger` — repeat while attached

`Interval` is in milliseconds and defaults to 500. Disabling the trigger or
detaching the owner cancels the timer. Reattaching starts a fresh interval.

```xml
<OnTimerTrigger Interval="500">
  <ItemsControl.Refresh/>
</OnTimerTrigger>
```

### `DataTrigger` — apply values while a condition holds

Set `Condition` explicitly. A true condition runs the actions once on entry.
Sending `DataTrigger.ForceApplyActions` to the trigger keeps the actions
active regardless of the condition until `DataTrigger.RevokeForceApplyActions`.
The trigger still needs an attached host and must be enabled.
`ApplyPropertyAction` overrides an individual property until the condition
becomes false or the trigger detaches. Values written to the underlying
property during that time become visible on exit. Ordinary `Setter` writes
persist. When several actions or managed states override the same property, the
most recently activated one wins. Lower layers keep their current values as
states change. Removing a hidden layer leaves the visible value alone. Removing
the last layer reveals the latest base value, including any binding updates.

```xml
<Node2D>
  <Node.Triggers>
    <DataTrigger Condition="{Binding DataContext/IsBusy}">
      <ApplyPropertyAction Property="Opacity" Value="0.5"/>
    </DataTrigger>
  </Node.Triggers>
</Node2D>
```

The normal binding pass updates the condition. In a headless test, call
`core.advanceFrame()`, `core.runAllPrograms(root)` and `core.flushQueue()`.

### Kanzi coverage

The [Kanzi 4.1.2 trigger reference](https://docs.kanzi.com/4.1.2/en/working-with/triggers/reference-for-triggers.html)
lists 110 entries. The table maps each entry to an Orca general trigger or
an event produced by an Orca component. List boxes share the scrolling
events of their underlying viewport, so those events count in both families.
The count measures catalog coverage. The behavior notes below use the
[animation player](https://docs.kanzi.com/4.1.2/en/reference/kanzi-runtime-api/classkanzi_1_1AnimationPlayer.html),
[scroll view](https://docs.kanzi.com/4.1.2/en/reference/kanzi-runtime-api/classkanzi_1_1ScrollViewConcept.html)
and [state manager](https://docs.kanzi.com/4.1.2/en/reference/kanzi-lua-api/class/StateManagerMetadata.html)
references. Orca uses its own XML names, animation clock and input adapters.
Exact gesture thresholds and motion curves can vary by platform.

Use `MessageTrigger Message="Producer.Event"` for the event columns.
For example, focus gained and lost map to `Node.SetFocus` and
`Node.KillFocus`. For general triggers, use the element directly.

| Family | Entries | Producer | Orca events or elements |
|---|---:|---|---|
| Activities | 5 | `Activity` | `Activated`, `Activating`, `Deactivated`, `Deactivating`, `StatusChanged` |
| Activity hosts | 2 | `ActivityHost` | `ActivityPrefabAttached`, `ActivityPrefabDetached` |
| Animations | 3 | `AnimationPlayer` | `Completed`, `Started`, `Stopped` |
| Buttons | 6 | `Button` | `Cancel`, `Click`, `Down`, `Enter`, `Leave`, `LongPress` |
| Focus | 6 | `Node` | `AboutToGainFocus`, `AboutToLoseFocus`, `FocusEnteredScope`, `SetFocus`, `FocusLeftScope`, `KillFocus` |
| Overlays | 5 | `Popup` | `InputOutside`, `BroughtToFront`, `OverlayGainedFocus`, `OverlayLostFocus`, `SentToBack` |
| General | 4 | — | `DataTrigger`, `OnAttachedTrigger`, `OnPropertyChangedTrigger`, `OnTimerTrigger` |
| Clicks | 5 | `InputManipulator` | `Click`, `ClickBegin`, `ClickCanceled`, `ClickEnter`, `ClickLeave` |
| Drag and drop | 4 | `InputManipulator` | `DragAndDropCanceled`, `DragAndDropFinished`, `DragAndDropMoved`, `DragAndDropStarted` |
| Keys | 3 | `InputManipulator` | `KeyCanceled`, `KeyPressed`, `KeyReleased` |
| Long presses | 2 | `InputManipulator` | `LongPress`, `LongPressCanceled` |
| Multi-clicks | 3 | `InputManipulator` | `IntermediateClick`, `MultiClick`, `MultiClickCanceled` |
| Navigation keys | 3 | `InputManipulator` | `KeyNavigationCanceled`, `KeyNavigationFinished`, `KeyNavigationStarted` |
| Pan | 6 | `InputManipulator` | `PanCanceled`, `PanEntered`, `PanFinished`, `PanLeft`, `PanMoved`, `PanStarted` |
| Pinch | 4 | `PinchManipulator` | `PinchCanceled`, `PinchFinished`, `PinchMoved`, `PinchStarted` |
| List rows and targets | 4 | `ListBox` | `ItemVisible`, `ItemSelected`, `ItemHidden`, `TargetChanged` |
| List scrolling | 5 | `Node2D` | `ScrollFinished`, `ScrollStarted`, `Scrolled`, `UserScrollFinished`, `UserScrollStarted` |
| Page hosts | 2 | `PageHost` | `NavigationFinished`, `NavigationStarted` |
| Pages | 2 | `Page` | `Activated`, `Deactivated` |
| Prefabs | 1 | `PrefabView2D` | `AsynchronousLoadCompleted` |
| Eased interpolation | 1 | `PropertyTargetEasingInterpolator` | `Completed` |
| Spring interpolation | 1 | `PropertyTargetInterpolator` | `Completed` |
| Range controls | 3 | `Range` | `ValueChangeFinished`, `ValueChangeStarted`, `ValueChanged` |
| Scroll views | 7 | `Node2D` | `ScrollFinished`, `ScrollStarted`, `ScrollZoomed`, `Scrolled`, `SnapRequest`, `UserScrollFinished`, `UserScrollStarted` |
| State managers | 4 | `StateManagerController` | `StateEntered`, `StateLeft`, `TransitionFinished`, `TransitionStarted` |
| Text composition | 3 | `Input` | `CompositionTextChanged`, `CompositionTextCommitted`, `TextCompositionCanceled` |
| Editing and input methods | 8 | `Input` | `CursorMoved`, `EditingFinished`, `EditingStarted`, `EnteredEditingState`, `LeftEditingState`, `InputMethodAction`, `InputMethodAvailable`, `InputMethodUnavailable` |
| Text and selection | 4 | `Input` | `SelectionChanged`, `SelectionCleared`, `SelectionStarted`, `TextChanged` |
| Toggle buttons | 3 | `ToggleSwitch` | `StateToggled`, `ToggledOff`, `ToggledOn` |
| Toggle groups | 1 | `ToggleSwitchGroup` | `Toggled` |

### Message families

- Set `IsFocusScope="true"` on a container to track focus crossing its
  subtree. Modal popups form their own focus scopes. Switching between two
  inputs inside the same popup keeps the scope focused. Focus events carry
  `FocusReason`, including `Force`, `FocusChainNavigation`, `Hidden` and
  `ScopeDetached`. Popup stack events carry `ReasonValue` for the change.
- A button enters on press, leaves on exit, and can
  re-enter before release. A long press cancels the pending click.
  Set a unique `Value` on each `ToggleSwitch` in a `ToggleSwitchGroup` and
  bind the group's `SelectedValue` for exclusive selection. Each state change
  still sends `ToggleSwitch.Toggled` for existing handlers. `StateToggled`
  supplies both `IsOn` and integer `ToggleState` (0 or 1).
- [Text input](text-input.md) uses UTF-8 byte offsets. Input method lifecycle
  events follow the editing session. Native composition events depend on the
  platform adapter. `Input.Submit` is also available for form submission.
- [Activities](activities.md) default to exclusive activation and synchronous
  loading. Use `Parallel` on the host for concurrent activities and
  `LoadAsync` on activities that need background loading.
  `ActivityHost.ActivityPrefabLoadFailed` reports a load error.
- [Range controls](range.md) send `ValueChanged` for programmatic changes.
  The start and finish events bracket interactive changes.
- [Pinch and zoom](scroll-targets.md#pinch-and-zoom) work independently.
  Attach `PinchManipulator` for gesture events and set `ZoomEnabled="true"`
  to scale the viewport. [Snap points](scroll-targets.md#snap-points)
  use `SnapPointsX` for horizontal offsets and `SnapPoints` for vertical ones.
- `ListBox.ItemVisible` and `ItemHidden` correspond to loading and unloading
  retained rows. Both include `Item`, `Row` and zero-based `ItemIndex`. Scrolling a retained row out
  of view keeps it live. `ItemSelected` reports user selection, while
  `SelectionChanged` reports changes to the selected value. Both include
  `SelectedItemIndex` and `PreviousSelectedItemIndex`. A missing selection
  has index -1. You can also set `SelectedItemIndex` directly.
  Send `ListBox.ScrollToItem` with `Value` to center a row, or opt in with
  `CenterSelectedItem="true"`. `TargetChanged` reports the zero-based
  `ItemIndex` (also `Index`) and `Item`. [Trajectory lists](scroll-targets.md) report the row
  closest to the cursor through `TrajectoryListBox.TargetChanged` or
  `TrajectoryList3D.TargetChanged`.
- `PageHost.NavigateNext` and `NavigatePrevious` walk sibling pages.
  `LoopSubPages` enables wrapping. For a background prefab load, send
  `PrefabView2D.StartAsynchronousLoad` with an Orca prefab path in
  `PrefabTemplate` or `Prefab`. Its completion includes both fields and
  `Succeeded`. `LoadCompleted` covers both synchronous
  and asynchronous attempts.
- `StateManagerController.GoToState` accepts `StateGroup` and `State`.
  `GoToNextDefinedState` and `GoToPreviousDefinedState` follow declaration
  order and wrap with `LoopStates="true"`. Use `Immediate="true"` to skip
  interpolation for that group. Events carry `StateGroup` and either
  `EnteredState`, `LeftState`, or the transition pair `SourceState` and
  `TargetState`. Unnamed states use their controller value. `Group` and
  `Value` remain available.

### Animation playback

`AnimationPlayer.Play` restarts playback. A new play during playback sends
`Stopped` before `Started`. Pause and resume preserve the current time without
either event. At the final sample the player sends `Completed`. Target a player
by setting `TargetName` to its `PlayerName` or, by default, the host name.
All three events expose that name in `SourceName`.

`DurationScale="2"` doubles the duration. `RepeatCount` defaults to 1, and
a ping-pong pass includes the return trip. `Play` accepts additional duration
and repeat multipliers for one run. `RelativePlayback` adds numeric samples
to the starting value. Stopping restores the initial pose. On completion,
the last pose stays visible unless `RestoreOriginalValuesAfterPlayback` is set.
Lua tweens report `PropertyAnimation.Completed` with the short property name.

### Pointer and keyboard gestures

Attach `Components="InputManipulator"` to a custom interactive node. A press
starts click tracking. When movement reaches `RecognitionThreshold` on either
axis (5 pixels by default), the click is canceled and `PanStarted` fires.
A negative threshold disables that axis. The pan reports crossings of the pressed node's bounds while it holds
capture. Set `PanEnabled="false"` to let a click leave and re-enter before
release. Use `HoldInterval` in milliseconds to recognize a long press,
`DragEnabled="true"` for hold-to-drag, and `ClickCount` above one for
multi-click. `ClickInterval` defaults to 250 ms. Set
`SendIntermediateClicks="true"` for notifications before the final click.
Arrow keys and Tab generate the navigation events.

### Property target interpolators

Set `InterpolatedPropertyType` or `InterpolatedProperty` to a local property
name. Writes after startup set a new destination. `InterpolatedPropertyField`
defaults to `Whole`. Use a reflected field such as `X` or `Translation.Y` to
animate only that part. The other fields update immediately.

Easing uses 1000 ms, `Linear`, and `In` by default. A replacement animation
starts at the current sample unless you set
`InterpolationIfInterruptedMode="StartFromCurrentTargetValue"`. Disabling
the component with `PropertyTargetEasingInterpolator.SetEnabled` applies
the pending value immediately. Supply `Enabled` and an optional `TargetName`.

Only the latest destination completes. Both components send `Property` and
`SourceName` (the `InterpolatorName` or host name). Easing requires
`NotifyInterpolationCompleted="true"` to send `Completed`. The spring sends
it by default.

```xml
<Node2D Components="PropertyTargetEasingInterpolator" Width="40"
        InterpolatedProperty="Node.Width" InterpolationDuration="250"
        EasingFunction="Quad" EasingMode="Out" NotifyInterpolationCompleted="true">
  <Node.Triggers>
    <MessageTrigger Message="PropertyTargetEasingInterpolator.Completed"
                    Argument="Property" Equals="Width">
      <Setter Property="Opacity" Value="1"/>
    </MessageTrigger>
  </Node.Triggers>
</Node2D>
```

`InterpolationDuration` uses milliseconds. For a damped spring, attach
`PropertyTargetInterpolator` and set `Acceleration` and `Drag` (defaults 1 and 0).
Orca uses a non-overshooting spring model. Both components support
integers, floats, colors, vectors and transforms.
Use one interpolator per destination property.

---

## Action types

### `HideAction` — hide a node

Sets `Visible="false"` on the node at `Path`. The path is resolved relative to the dispatch sender (the node that owns the trigger).

```xml
<EventTrigger RoutedEvent="Node.LeftButtonUp">
  <HideAction Path="../Overlay"/>
</EventTrigger>
```

`Path` supports relative segments: `..` goes to the parent, names descend into children. `../Sibling/Child` is a valid path.

### `Setter` — set an arbitrary property

Sets a property on the sender or an optional relative `Target` to a literal
value. Both short and qualified property names work.

```xml
<EventTrigger RoutedEvent="Node.LeftButtonUp">
  <Setter Property="Visible" Value="false"/>
</EventTrigger>
```

### Generated message actions — `Category.MessageName`

Any registered message can be used as an action directly by its dotted name. The codegen produces a typed action class for every message. When used as an action, its properties become the message payload.

**Show a modal screen:**

```xml
<EventTrigger RoutedEvent="Node.LeftButtonUp">
  <Screen.ShowModal Path="MyApp/Screens/SettingsPopup"/>
</EventTrigger>
```

**Forward an event to another node** (`Target` resolves the receiver):

```xml
<!-- Source fires LeftButtonUp → sends RightButtonUp to Receiver -->
<EventTrigger RoutedEvent="Node.LeftButtonUp">
  <Node.RightButtonUp Target="../Receiver"/>
</EventTrigger>
```

`Target` is optional. When omitted the message bubbles from the sender through its ancestors, just like a real event — useful for action chains that any ancestor can handle without hard-coding a path.

---

## Inline shorthand — event attribute syntax

For single-action triggers on mouse and other event properties, you can skip the `<Node.Triggers>` block entirely. Assign an XML fragment as the attribute value:

```xml
<!-- Longhand -->
<TextBlock Name="CloseButton" Text="Close">
  <Node.Triggers>
    <EventTrigger RoutedEvent="Node.LeftButtonUp">
      <HideAction Path="../Overlay"/>
    </EventTrigger>
  </Node.Triggers>
</TextBlock>

<!-- Inline shorthand — identical behaviour -->
<TextBlock Name="CloseButton" Text="Close"
    LeftButtonUp="{HideAction Path=../Overlay}"/>
```

The parser wraps the fragment in an `EventTrigger` whose `RoutedEvent` is derived from the attribute name (`LeftButtonUp` → `Node.LeftButtonUp`). The `{}` delimiters mark the value as an object fragment rather than a plain string.

The shorthand works for any event-typed property, including custom ones:

```xml
<Input Name="CommandInput" PlaceholderText="Enter command..."
    Submit="{Screen.ShowModal Path=MyApp/Screens/Help}"/>
```

### Named controller handlers and serialization

A plain event attribute names a function on the nearest controller:

```xml
<StackView Controller="MyApp/Scripts/Compose">
  <Input Name="Message" Submit="SendMessage"/>
</StackView>
```

The controller path and handler name survive scene serialization and template
instantiation. Each instance loads its own controller. Controller loading is
queued before named handlers regardless of attribute order; an explicit name
takes precedence over the `ChildName_EventName` naming convention.

Lua can replace a handler with a function, rebind it by assigning a controller
function name, or clear it with `nil`. Replacing a pending declaration prevents
that declaration from restoring the old handler and leaves other queued events
intact. Lua closures and registry references are runtime values and are omitted
from serialized scenes. Persist named declarations when a cloned template must
recreate behavior. An explicit clear serializes as an empty event declaration,
so a controller naming convention cannot silently restore it on reload.

---

## How dispatch works

When a trigger fires, it sends `Action.Dispatch` to each child in order.
Generated message actions resolve `Target` relative to the trigger owner.
Omitting `Target` selects the owner itself.

| Dispatch mode | Default route with a target | Default route without a target |
|---|---|---|
| `Send` (synchronous) | Direct | Bubbling |
| `Post` (queued) | Bubbling | Bubbling |

Set `Routing` to override either default. `Direct` visits only the target.
`Bubbling` starts at the target and walks upward. `Tunneling` walks from
the root to the target. `TunnelingBubbling` visits the target once between
the two phases. A handler can stop delivery before the next node.

`Mode="Post"` queues a copy of the arguments, including the sender's current
data context when the message has an unset `DataContext` field. In Lua,
`node:send(...)` is direct and `node:post(...)` queues the message.

---

## Full example — modal popup with close button

```xml
<!-- MainScreen.xml -->
<Screen Name="MainScreen" Width="800" Height="600">
  <StackView class="toolbar">
    <TextBlock Name="SettingsButton" Text="Settings"
        LeftButtonUp="{Screen.ShowModal Path=MyApp/Screens/SettingsPopup}"/>
  </StackView>
</Screen>
```

```xml
<!-- SettingsPopup.xml -->
<Popup Name="SettingsPopup">
  <Grid Rows="auto 1fr auto">
    <TextBlock Text="Settings" class="title"/>
    <!-- content -->
    <TextBlock Name="SettingsPopupClose" Text="Done"
        LeftButtonUp="{Popup.ClosePopup}"/>
  </Grid>
</Popup>
```

The close button sends `Popup.ClosePopup` up the responder chain — no `Target` needed because `Popup` handles it on itself. No Lua required.

---

## Chaining triggers

Multiple triggers on the same node fire independently. Multiple actions inside one trigger fire in document order.

```xml
<TextBlock Name="DestructiveButton" Text="Delete">
  <Node.Triggers>
    <EventTrigger RoutedEvent="Node.LeftButtonUp">
      <HideAction Path="../ConfirmPanel"/>
      <HideAction Path="../ItemList"/>
      <Screen.ShowModal Path="MyApp/Screens/DeleteConfirm"/>
    </EventTrigger>
    <EventTrigger RoutedEvent="Node.RightButtonUp">
      <Screen.ShowModal Path="MyApp/Screens/ContextMenu"/>
    </EventTrigger>
  </Node.Triggers>
</TextBlock>
```

---

## When to use a Lua controller instead

Triggers and actions cover stateless, declarative reactions. Reach for a Lua controller when:

- The handler needs to read or compute values (e.g. validate input before submitting)
- The action depends on runtime state not available as a property binding
- You need to mutate a DataSource (until `DataSource.Add` / `DataSource.Remove` actions land)

See [Controller authoring](../../lua-scene-loading.md) for the controller pattern.
