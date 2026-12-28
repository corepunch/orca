local core = require "orca.core"
local fs = require "orca.filesystem"
require "orca.UIKit"

local root = assert(fs.loadObjectFromXmlString([[
<Node2D Width="1" Height="2">
  <Node.Triggers>
    <MessageTrigger Message="Range.ValueChanged" MessageSource="Range" ConditionMode="All">
      <MessageTrigger.Conditions>
        <MessageCondition Argument="OldValue" Comparison="LessThan" Value="0.4"/>
        <MessageCondition Argument="Value" Comparison="GreaterThanOrEqual" Value="0.6"/>
      </MessageTrigger.Conditions>
      <Setter Property="Width" Value="10"/>
    </MessageTrigger>
    <MessageTrigger Message="Range.ValueChanged" MessageSource="Range" ConditionMode="Any">
      <MessageTrigger.Conditions>
        <MessageCondition Argument="Value" Comparison="LessThan" Value="0.2"/>
        <MessageCondition Argument="Value" Comparison="GreaterThan" Value="0.8"/>
      </MessageTrigger.Conditions>
      <Setter Property="Height" Value="20"/>
    </MessageTrigger>
    <MessageTrigger Message="Range.ValueChanged" MessageSource="Range" ConditionMode="All"
                    Argument="Value" Equals="0.9">
      <MessageTrigger.Conditions>
        <MessageCondition Argument="OldValue" Comparison="GreaterThan" Value="0.5"/>
      </MessageTrigger.Conditions>
      <Setter Property="Opacity" Value="0.5"/>
    </MessageTrigger>
  </Node.Triggers>
  <Range Name="Range" MinimumValue="0" MaximumValue="1" Value="0"/>
</Node2D>]]))
local range = root:findChild("Range", false)
assert(range, "range source is present")

range.Value = 0.6
core.flushQueue()
assert(root.Width == 10, "all mode matches typed relational conditions")
assert(root.Height == 2, "any mode rejects when no condition matches")
range.Value = 0.9
core.flushQueue()
assert(root.Height == 20, "any mode matches one condition")
assert(root.Opacity == 0.5, "legacy equality shorthand combines with Conditions in all mode")
range.Value = 0.1
core.flushQueue()
assert(root.Height == 20, "relational values are evaluated on each message")

local trigger = core.MessageTrigger { Message="Input.Submit", Conditions={
  core.MessageCondition { Argument="Text", Comparison="NotEqual", Value="skip" }
} }
trigger:addChild(core.Setter { Property="Height", Value="40" })
root.Triggers = {trigger}
root:send("Input.Submit", {Text="skip"})
assert(root.Height == 20, "string inequality rejects a matching value")
root:send("Input.Submit", {Text="next"})
assert(root.Height == 40, "Lua-created message conditions match strings")
trigger.Conditions = {core.MessageCondition {Argument="Unknown", Value="missing"}}
root.Height = 5
root:send("Input.Submit", {Text="next"})
assert(root.Height == 5, "a missing argument fails closed")
trigger.Message = "Node.KeyDown"
trigger.Conditions = {core.MessageCondition {Argument="keyCode", Value="oops"}}
root:send("Node.KeyDown", {keyCode=0})
assert(root.Height == 5, "invalid numeric literals do not match zero")
trigger.Message = "Node.ScrollWheel"
trigger.Conditions = {core.MessageCondition {
  Argument="timestamp", Comparison="GreaterThan", Value="2147483647"
}}
collectgarbage("collect")
root:send("Node.ScrollWheel", {timestamp=3000000000})
assert(root.Height == 40, "unsigned sample times retain their range after collection")
root:clear()
print("PASS: MessageTrigger all/any typed conditions and equality shorthand")
