# Message Actions

Orca represents every generated message as both:

- a typed C payload struct for handlers
- a generated `SendMessageAction` subclass for XML and Lua construction

That keeps C handlers fast and typed while making message dispatch look like
ordinary object/action dispatch in authoring surfaces.

## Model

`Action` is the base executable object. It defines the dispatch contract:

```xml
<class name="Action">
  <messages>
    <message name="Dispatch">
      <field name="Sender" type="Object" pointer="true"/>
    </message>
  </messages>
</class>
```

`Action` itself is only the contract. Concrete actions handle
`Action.Dispatch`.

`SendMessageAction` is the generic base for generated message actions. It owns
the common dispatch properties and the single shared dispatch handler:

```xml
<class name="SendMessageAction" parent="Action">
  <property name="Target" type="string"/>
  <property name="Mode" type="DispatchMode" default="Send"/>
  <property name="Routing" type="MessageRouting"/>
  <handle message="Action.Dispatch"/>
</class>
```

Every `.cgen` `<message>` automatically gets a generated action class:

```xml
<Screen.ShowModal Path="Example/Screens/GetStartedPopup"/>
<Popup.ClosePopup ReturnValue="1"/>
<Node.RightButtonUp Target="../Receiver"/>
```

The XML-facing class name is the message name. The generated C symbol is
sanitized, for example `Screen_ShowModalAction`.

## Dispatch Flow

Triggers still own trigger semantics:

```text
MessageTrigger or EventTrigger matches a delivered message
  -> base Trigger sends Action.Dispatch { Sender = trigger owner }
  -> each child action executes itself
```

Generated message actions inherit the `SendMessageAction` handler. That handler
finds the concrete generated payload component on the action object, uses that
component's class ID as the message ID, and sends the component data as the
typed payload:

```text
Screen.ShowModal action
  -> SendMessageAction calls OBJ_FindByPath(Sender, Target)
     Target is a slash path: "Body/NavBar", "../Sibling", "./Self"
     If Target is empty, Sender is used directly.
  -> finds the Screen_ShowModalAction payload component
  -> send/post ID_Screen_ShowModal with Screen_ShowModalEventArgs payload
```

The default `Mode` is synchronous `Send`. An explicit target defaults to direct
delivery. An implicit target defaults to bubbling from the trigger owner.
`Routing` can select direct, bubbling, tunneling, or both phases. With
`Mode="Post"` the queue owns a copy of the payload and remembers the explicit
route. Posted messages default to bubbling even with an explicit target.
Delivery resolves the path when dispatch begins, retains it for both phases,
and passes the original target to each receiver for `MessageSource` filtering.
The default source is the host (`.`). An explicit empty string accepts every
source on the route.

The node owns its `Triggers` array. The entries have a weak owner link and
stay outside the layout tree. Attachment, removal and array replacement
manage timer and property subscriptions. Binding evaluation visits the
array in the owner's context. Data triggers use the state override mechanism
to preserve underlying values and bindings. See the [XML trigger guide](../app/xml/triggers-actions-messages.md).

If a generated message payload declares a `DataContext` object field and it is
unset, each dispatch inherits the triggering node's current data context. This lets XML
actions carry an item record to their destination without controller code.

## Runtime Metadata

There is no separate message registry. Message metadata lives in the generated
message-action `ClassDesc`:

- `ClassName` is the dotted message name, such as `Screen.ShowModal`
- `ClassID` is the message hash
- direct properties are only payload fields
- `Target`, `Mode` and `Routing` are inherited from `SendMessageAction`

Lua `object:send("Message.Name", ...)` creates the generated message-action
object, fills its payload fields, and dispatches `Action.Dispatch`. It no
longer builds an ad-hoc message payload buffer or consults a separate
`core.message_types` table.

## C Handlers

C handlers continue to receive typed payload structs:

```c
HANDLER(Screen, Screen, ShowModal) {
  if (!pShowModal || !pShowModal->Path) return FALSE;
}
```

The generated action struct keeps the payload fields first so the component can
be passed as the corresponding `EventArgs` payload. The generic
`SendMessageAction` handler passes the generated component data directly to
the synchronous dispatcher or to the queue for copying.

## Removed Baggage

This model removes:

- the legacy XML-facing generic message-dispatch adapter
- adapter-specific fake message-field properties
- XML parser ordering special cases for `Message=...`
- inline lowering to a generic adapter
- per-message generated `Action.Dispatch` handlers
- the runtime `core.message_types` registry
- Lua's hand-built message payload buffer path

Generated message actions are now data-only message payload components that
inherit one generic dispatch implementation.
