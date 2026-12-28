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

`Message` accepts a dotted message name from any loaded module. An optional
`MessageSource` restricts the match to one originating node. Use `Argument` and
`Equals` together to compare one reflected string, number, boolean or enum field.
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

Fires whenever the named property changes. Optionally watches a different node via `SourceNode`.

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

`Interval` is in milliseconds and defaults to 1000. Disabling the trigger or
detaching the owner cancels the timer. Reattaching starts a fresh interval.

```xml
<OnTimerTrigger Interval="500">
  <ItemsControl.Refresh/>
</OnTimerTrigger>
```

### `DataTrigger` — apply values while a condition holds

Set `Condition` explicitly. A true condition runs the actions once on entry.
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

### Message families

| Producer | Messages and usage |
|---|---|
| `Node` | `PointerCanceled`, `MouseEnter`, `MouseLeave`, `AboutToGainFocus`, `AboutToLoseFocus`, `SetFocus`, `KillFocus`. Mark a container with `IsFocusScope="true"` for `FocusEnteredScope` and `FocusLeftScope`. |
| `Button` | `Down`, `Enter`, `Leave`, `Cancel`, `Click`, `LongPress`. A long press cancels the pending click. |
| `Input` | `EditingStarted`, `EditingFinished`, `TextChanged`, `CursorMoved`, `Submit`, `PointerEntered`, `PointerLeft`, `ClickStarted`, `ClickCanceled`, `LongPress`. |
| [Text editing](text-input.md) | `Input.EnteredEditingState`, `LeftEditingState`, `InputMethodAvailable`, `InputMethodUnavailable`, `InputMethodAction`, `CompositionTextChanged`, `CompositionTextCommitted`, `TextCompositionCanceled`, `SelectionStarted`, `SelectionChanged`, `SelectionCleared`. |
| [Activities](activities.md) | `Activity.Activating`, `Activated`, `Deactivating`, `Deactivated`, `StatusChanged`. The host sends `ActivityHost.ActivityPrefabAttached`, `ActivityPrefabDetached` and `ActivityPrefabLoadFailed`. |
| [Range controls](range.md) | `Range.ValueChangeStarted`, `ValueChanged` and `ValueChangeFinished`. |
| [Pinch and zoom](scroll-targets.md#pinch-and-zoom) | `PinchManipulator.PinchStarted`, `PinchMoved`, `PinchFinished`, `PinchCanceled` and `Node2D.ScrollZoomed`. |
| [Scroll destinations](scroll-targets.md) | `Node2D.SnapRequest`, `TrajectoryListBox.TargetChanged` and `TrajectoryList3D.TargetChanged`. The 2D list also sends `ItemVisible`, `ItemHidden` and `ItemSelected`. |
| Selection controls | `CheckBox.CheckedChanged`, `ToggleSwitch.Toggled`, `ListBox.SelectionChanged`. |
| `ListBox` | `ItemVisible` and `ItemHidden` report creation and release of retained rows, with `Item` and `Row` fields. Scrolling a retained row offscreen keeps it live. |
| `Node2D` | `UserScrollStarted` and `UserScrollFinished` bracket direct touch. `ScrollStarted`, `Scrolled` and `ScrollFinished` include momentum and programmatic offsets. |
| Pages and popups | `Page.Activated`, `Page.Deactivated`, `PageHost.NavigationStarted`, `PageHost.NavigationFinished`, `Popup.BroughtToFront`, `Popup.SentToBack`, `Popup.InputOutside`. |
| `PrefabView2D` | `LoadCompleted` includes the requested `Prefab` and a boolean `Succeeded` for the synchronous load attempt. |
| `StateManagerController` | `StateEntered`, `StateLeft`, `TransitionStarted`, `TransitionFinished`. Filter on `Group` or the state's `Value`. |
| Animation | `AnimationPlayer.Started`, `AnimationPlayer.Stopped`, `AnimationPlayer.Completed`, `PropertyAnimation.Completed`. The latter carries the short property name. |

For a custom interactive node, attach `Components="InputManipulator"`. Use
`InputManipulator.ClickBegin`, `Click`, `ClickCanceled`, `LongPress` and
`LongPressCanceled` with `HoldInterval` in milliseconds. Set `ClickCount` above
one for `IntermediateClick`, `MultiClick` and `MultiClickCanceled`. Set
`DragEnabled="true"` for hold-to-drag. Both `Pan` and `DragAndDrop` have
`Started`, `Moved`, `Finished` and `Canceled` messages. Keyboard messages
include `KeyPressed`, `KeyReleased`, `KeyCanceled` and the corresponding
`KeyNavigationStarted`, `KeyNavigationFinished` and `KeyNavigationCanceled`
for arrows and Tab.

### Kanzi coverage

The [Kanzi trigger reference](https://docs.kanzi.com/4.1.2/en/working-with/triggers/reference-for-triggers.html)
lists four general trigger types. Orca covers all four through `DataTrigger`,
`OnAttachedTrigger`, `OnPropertyChangedTrigger` and `OnTimerTrigger`.
Use Orca's dotted names for specialized messages. A `MessageTrigger` can
observe any named message that reaches its host. The producer still needs
to recognize the event and send the message.

When porting an application, map Kanzi messages to the Orca producers above.
An [ActivityHost](activities.md) defaults to exclusive activation and
synchronous loading. Use `Parallel` on the host for concurrent activities
and `LoadAsync` on each Activity that needs background loading.
[Scroll snapping](scroll-targets.md#snap-points) uses `SnapPointsX` for
horizontal offsets and `SnapPoints` for vertical ones. Both 2D and 3D
trajectory lists can follow smooth curves through authored points.
[Input](text-input.md) uses UTF-8 byte offsets.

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

When a trigger fires it sends `Action.Dispatch` to each of its children in order. `SendMessageAction` (the base of all generated message actions) handles `Action.Dispatch` as follows:

1. **Explicit `Target`** — resolves the path relative to the sender and calls `OBJ_SendMessageW` on it directly.
2. **No `Target`** — walks the sender's ancestor chain until a handler claims the message, then stops. This is the responder-chain behaviour.
3. **`Routing`** overrides the synchronous route. `Direct` visits only the target. `Bubbling` walks upward. `Tunneling` walks from the root to the target. `TunnelingBubbling` visits the target once between the two phases.
4. **`Mode="Post"`** queues a message for the event loop, which uses its normal bubbling path. In Lua, `node:send(...)` is direct and `node:post(...)` queues the message.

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
