local core = require "orca.core"
require "orca.UIKit"
local fs = require "orca.filesystem"

local field = assert(fs.loadObjectFromXmlString([[
<TextBlock Text="base" Opacity="1">
  <Node.Triggers>
    <DataTrigger Condition="false">
      <ApplyPropertyAction Property="Text" Value="first"/>
      <ApplyPropertyAction Property="Opacity" Value="0.5"/>
    </DataTrigger>
    <DataTrigger Condition="false">
      <ApplyPropertyAction Property="Text" Value="second"/>
      <ApplyPropertyAction Property="Opacity" Value="0.25"/>
    </DataTrigger>
  </Node.Triggers>
</TextBlock>]]))
local first, second = field.Triggers[1], field.Triggers[2]
first.Condition = true
second.Condition = true
assert(field.Text == "second" and field.Opacity == 0.25)
field.Text, field.Opacity = "edited", 0.75
first.Condition = false
assert(field.Text == "second" and field.Opacity == 0.25, "hidden removal leaves the winner alone")
second.Condition = false
assert(field.Text == "edited" and field.Opacity == 0.75, "base writes survive out-of-order removal")
first.Condition = true
second.Condition = true
first.Condition = false
first.Condition = true
assert(field.Text == "first" and field.Opacity == 0.5, "reactivation takes precedence")
first.Enabled = false
assert(field.Text == "second" and field.Opacity == 0.25, "disabling reveals the next active layer")
first.Enabled = true
field.Triggers = nil
assert(field.Text == "edited" and field.Opacity == 0.75, "detachment releases every layer")

local model = assert(fs.loadXmlDataStringWithSchema('<LayerRecord Title="bound base"/>',
  '<Schema><Entity Name="LayerRecord"><Column Name="Title" Type="string"/></Entity></Schema>'))
local bound = assert(fs.loadObjectFromXmlString([[
<TextBlock Text="{Binding DataContext/Title}">
  <Node.Triggers>
    <DataTrigger Condition="false">
      <ApplyPropertyAction Property="Text" Value="visible override"/>
    </DataTrigger>
  </Node.Triggers>
</TextBlock>]]))
bound.DataContext = model
core.flushQueue(); core.advanceFrame(); core.runAllPrograms(bound); core.flushQueue()
local bindingLayer = bound.Triggers[1]
assert(bound.Text == "bound base", "binding initializes the base value")
bindingLayer.Condition = true
model.Title = "updated base"
core.flushQueue(); core.advanceFrame(); core.runAllPrograms(bound); core.flushQueue()
assert(bound.Text == "visible override", "a binding update stays hidden below an action override")
bindingLayer.Condition = false
assert(bound.Text == "updated base", "removing an action reveals the latest bound base value")

local box = assert(fs.loadObjectFromXmlString([[
<Node2D Width="6" Components="StateManagerController" ActiveState="Narrow" ReducedMotion="true">
  <Node.Triggers>
    <DataTrigger Condition="false"><ApplyPropertyAction Property="Width" Value="42"/></DataTrigger>
  </Node.Triggers>
  <StateManagerController.StateManager>
    <StateManager>
      <StateGroup Name="Size" ControllerProperty="ActiveState">
        <StateTransition Duration="0.5"/>
        <State Value="Narrow" Node.Width="10"/>
        <State Value="Wide" Node.Width="30"/>
        <State Value="Plain"/>
      </StateGroup>
    </StateManager>
  </StateManagerController.StateManager>
</Node2D>]]))
local trigger = box.Triggers[1]
assert(box.Width == 10)
trigger.Condition = true
box.ActiveState = "Wide"
box:send("Object.Animate")
assert(box.Width == 42, "a hidden state change cannot displace a newer action")
trigger.Condition = false
assert(box.Width == 30, "the current state is revealed")
trigger.Condition = true
box.ActiveState = "Plain"
box:send("Object.Animate")
box.Width = 12
assert(box.Width == 42, "state removal under a trigger preserves its value")
trigger.Condition = false
assert(box.Width == 12, "last release reveals the authored width")
core.flushQueue()
print("PASS: layered property actions, strings, managed states and base writes")
