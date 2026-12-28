local core = require "orca.core"
require "orca.UIKit"
local fs = require "orca.filesystem"

local root = assert(fs.loadObjectFromXmlString([[
<Node2D Name="Root">
  <Node.Triggers>
    <MessageTrigger Message="Button.Click" MessageSource="Source">
      <Setter Property="Width" Value="80"/>
    </MessageTrigger>
    <MessageTrigger Message="Node.KeyDown" MessageSource="Source" Argument="keyCode" Equals="42">
      <Setter Property="Height" Value="40"/>
    </MessageTrigger>
  </Node.Triggers>
  <Node2D Name="Source" Visible="true">
    <Node.Triggers>
      <OnAttachedTrigger>
        <Setter Property="Opacity" Value="0.5"/>
      </OnAttachedTrigger>
      <EventTrigger RoutedEvent="Button.Click" SetMessageHandled="false">
        <HideAction Path="."/>
        <Setter Property="Node.Opacity" Value="0.25"/>
      </EventTrigger>
      <MessageTrigger Message="Input.Submit" Argument="Text" Equals="go">
        <Setter Property="Visible" Value="true"/>
      </MessageTrigger>
      <MessageTrigger Message="Input.Submit" Enabled="false">
        <Setter Property="Height" Value="90"/>
      </MessageTrigger>
      <OnPropertyChangedTrigger Property="Node.Visible">
        <Setter Property="Width" Value="25"/>
      </OnPropertyChangedTrigger>
    </Node.Triggers>
  </Node2D>
  <Node2D Name="Observer">
    <Node.Triggers>
      <OnPropertyChangedTrigger SourceNode="../Source" Property="Opacity">
        <Setter Property="Visible" Value="false"/>
      </OnPropertyChangedTrigger>
    </Node.Triggers>
  </Node2D>
  <Node2D Name="Bound" Visible="true" Opacity="0.75">
    <Node.Triggers>
      <DataTrigger Condition="{Binding Visible}">
        <ApplyPropertyAction Property="Opacity" Value="0.5"/>
        <Setter Target="../Observer" Property="Width" Value="65"/>
      </DataTrigger>
    </Node.Triggers>
  </Node2D>
</Node2D>]]))

local source = root:findChild("Source", false)
local observer = root:findChild("Observer", false)
local bound = root:findChild("Bound", false)
assert(source.Opacity == 0.5, "OnAttached runs on the host")
observer:post("Button.Click")
core.flushQueue()
assert(root.Width ~= 80, "ignore a different source")
source:post("Button.Click")
core.flushQueue()
assert(root.Width == 80, "routed message keeps the original source")
assert(not source.Visible and source.Opacity == 0.25, "all actions run, even after HideAction")
assert(source.Width == 25 and not observer.Visible, "local and sibling watches resolve host paths")
source:send("Input.Submit", { Text = "stop" })
assert(not source.Visible, "string argument filter rejects different input")
source:send("Input.Submit", { Text = "go" })
assert(source.Visible and source.Height ~= 90, "message payload and enabled guard")
source:post("Node.KeyDown", { keyCode = 41 })
core.flushQueue()
assert(root.Height ~= 40)
source:post("Node.KeyDown", { keyCode = 42 })
core.flushQueue()
assert(root.Height == 40, "numeric argument filter")

local function evaluate()
  core.advanceFrame()
  core.runAllPrograms(root)
  core.flushQueue()
end
evaluate()
assert(bound.Opacity == 0.5 and observer.Width == 65, "condition evaluates in the owner's context")
observer.Width = 1
bound.Opacity = 0.25
evaluate()
assert(bound.Opacity == 0.5 and observer.Width == 1, "keep override and fire once per rising edge")
bound.Visible = false
evaluate()
assert(bound.Opacity == 0.25, "reveal latest base value on exit")
bound.Visible = true
evaluate()
assert(bound.Opacity == 0.5 and observer.Width == 65, "reactivate after reentry")
bound:removeFromParent()
assert(bound.Opacity == 0.25, "detachment releases applied properties")
observer.Visible = true
observer:removeFromParent()
source.Opacity = 1
assert(observer.Visible, "detached observers stop watching")

local dynamic = core.MessageTrigger { Message = "Button.Click" }
dynamic:addChild(core.Setter { Property = "Opacity", Value = "0.75" })
source.Triggers = { dynamic }
assert(source.Triggers[1] == dynamic, "Lua trigger arrays return the original objects")
assert(not pcall(function() source.Triggers = { core.Setter {} } end), "reject non-trigger array entries")
source:send("Button.Click")
assert(source.Opacity == 0.75 and source.Visible, "replacement removes the old trigger list")
dynamic.Enabled = false
source.Opacity = 1
source:send("Button.Click")
assert(source.Opacity == 1, "disabling a live trigger stops dispatch")
dynamic.Enabled = true
source:send("Button.Click")
assert(source.Opacity == 0.75)
source.Triggers = nil
source.Opacity = 1
source:send("Button.Click")
assert(source.Opacity == 1, "clearing the array releases its subscriptions")
root:clear()

local later = assert(fs.loadObjectFromXmlString([[
<Node2D>
  <Node2D Name="First">
    <Node.Triggers>
      <OnPropertyChangedTrigger SourceNode="../Last" Property="Opacity">
        <Setter Property="Visible" Value="false"/>
      </OnPropertyChangedTrigger>
    </Node.Triggers>
  </Node2D>
  <Node2D Name="Last"/>
</Node2D>]]))
later:findChild("Last", false).Opacity = 0.75
assert(not later:findChild("First", false).Visible, "source resolution is independent of sibling order")
later:clear()
print("PASS: trigger lifecycle, message routing, argument filters and reversible data actions")
