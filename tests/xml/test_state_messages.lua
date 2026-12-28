local test = require "orca.test"
local core = require "orca.core"
require "orca.UIKit"
local fs = require "orca.filesystem"

local root = assert(fs.loadObjectFromString([[
<Node2D Components="StateManagerController" Opacity="1">
  <Node.Triggers>
    <MessageTrigger Message="StateManagerController.StateEntered">
      <Setter Property="Opacity" Value="0.5" />
    </MessageTrigger>
    <MessageTrigger Message="StateManagerController.StateLeft" Argument="Value" Equals="Closed">
      <Setter Property="Opacity" Value="0.25" />
      <Setter Property="Visible" Value="false" />
    </MessageTrigger>
  </Node.Triggers>
  <StateManagerController.StateManager>
    <StateManager>
      <StateGroup ControllerProperty="ActiveState">
        <State Value="Closed" Node.Width="10" />
        <State Value="Open" Node.Width="110" />
      </StateGroup>
    </StateManager>
  </StateManagerController.StateManager>
</Node2D>
]]))
root.ActiveState = "Closed"
core.flushQueue()
test.expect_eq(root.Width, 10, "legacy groups apply the matching state")
test.expect_eq(root.Opacity, 0.5, "StateEntered message fires for an initial legacy state")
root.ActiveState = "Open"
core.flushQueue()
test.expect_eq(root.Width, 110, "legacy group applies a new matching state")
test.expect_eq(root.Opacity, 0.5, "StateEntered follows StateLeft when the next state activates")
test.expect(not root.Visible, "StateLeft fires when a legacy state stops matching")

local managed = assert(fs.loadObjectFromXmlString([[
<Node2D Components="StateManagerController" ActiveState="Closed">
  <Node.Triggers>
    <MessageTrigger Message="StateManagerController.TransitionStarted" Argument="Group" Equals="Door">
      <Setter Property="Opacity" Value="0.5"/>
    </MessageTrigger>
    <MessageTrigger Message="StateManagerController.TransitionFinished" Argument="Value" Equals="Open">
      <Setter Property="Height" Value="42"/>
    </MessageTrigger>
  </Node.Triggers>
  <StateManagerController.StateManager>
    <StateManager>
      <StateGroup Name="Door" ControllerProperty="ActiveState">
        <StateTransition Duration="1"/>
        <State Value="Closed" Node.Width="10"/>
        <State Value="Open" Node.Width="110"/>
      </StateGroup>
    </StateManager>
  </StateManagerController.StateManager>
</Node2D>]]))
managed.ActiveState = "Open"
managed:send("Object.Animate")
assert(managed.IsTransitioning, "the state change starts a timed transition")
managed.ReducedMotion = true
core.flushQueue()
assert(not managed.IsTransitioning and managed.Width == 110)
assert(managed.Opacity == 0.5 and managed.Height == 42, "managed transition messages carry group and state")
print("PASS: state manager state trigger messages")
