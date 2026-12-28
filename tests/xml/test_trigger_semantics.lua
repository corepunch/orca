local test = require "orca.test"
local core = require "orca.core"
require "orca.UIKit"
local fs = require "orca.filesystem"

local attached = assert(fs.loadObjectFromXmlString([[
<Node2D Width="0">
  <Node.Triggers>
    <OnAttachedTrigger><Setter Property="Width" Value="1"/></OnAttachedTrigger>
  </Node.Triggers>
</Node2D>]]))
local attachedTrigger = attached.Triggers[1]
assert(attached.Width == 1, "OnAttached fires when its host first attaches")
attachedTrigger.Enabled = false
attached.Width = 2
attachedTrigger.Enabled = true
assert(attached.Width == 2, "enabling an attached trigger does not repeat OnAttached")
attached:clear()

local watched = assert(fs.loadObjectFromXmlString([[
<Node2D Width="4" Height="0" Opacity="1">
  <Node.Triggers>
    <OnPropertyChangedTrigger Property="Width" IgnoreInitialValue="false">
      <Setter Property="Height" Value="1"/>
    </OnPropertyChangedTrigger>
    <OnPropertyChangedTrigger Property="Width" IgnoreIdenticalValue="true">
      <Setter Property="Opacity" Value="0.25"/>
    </OnPropertyChangedTrigger>
  </Node.Triggers>
</Node2D>]]))
assert(watched.Height == 1, "IgnoreInitialValue=false fires once for the current source value")
watched.Height = 0
watched.Width = 4
assert(watched.Height == 1, "IgnoreIdenticalValue=false includes identical writes")
assert(watched.Opacity == 1, "IgnoreIdenticalValue suppresses identical sets")
watched.Width = 5
assert(watched.Opacity == 0.25, "IgnoreIdenticalValue still allows real changes")
watched:clear()

local messages = assert(fs.loadObjectFromXmlString([[
<Node2D Width="1" Height="2" Depth="3" Opacity="1">
  <Node.Triggers>
    <MessageTrigger Message="Node.KeyDown" MessageSource="">
      <Setter Property="Width" Value="10"/>
    </MessageTrigger>
    <MessageTrigger Message="Node.KeyDown">
      <Setter Property="Visible" Value="false"/>
    </MessageTrigger>
    <MessageTrigger Message="Node.KeyDown" MessageSource=".">
      <Setter Property="Depth" Value="7"/>
    </MessageTrigger>
    <MessageTrigger Message="Node.KeyDown" MessageSource="">
      <Setter Property="Height" Value="20"/>
    </MessageTrigger>
    <MessageTrigger Message="Node.KeyDown" MessageSource="Child">
      <Setter Property="Opacity" Value="0.5"/>
    </MessageTrigger>
  </Node.Triggers>
  <Node2D Name="Child"/>
</Node2D>]]))
local child = messages:findChild("Child", false)
child:post("Node.KeyDown", { keyCode = 4 })
core.flushQueue()
assert(messages.Width == 10 and messages.Depth == 3 and messages.Visible,
    string.format("empty MessageSource matches all sources while omitted source is the host (width=%g depth=%g source=%s)",
                  messages.Width, messages.Depth, tostring(messages.Triggers[1].MessageSource)))
assert(messages.Height == 20 and messages.Opacity == 0.5,
    "empty MessageSource accepts every source and paths select a source")
messages:post("Node.KeyDown", { keyCode = 4 })
core.flushQueue()
assert(messages.Depth == 7, "an explicit dot source filters to the trigger host")
assert(not messages.Visible, "omitted MessageSource defaults to the trigger host")
messages:clear()

local timer = core.OnTimerTrigger {}
assert(timer.Interval == 500, "OnTimer uses Kanzi's 500 ms default interval")
timer:clear()

local dataHost = assert(fs.loadObjectFromXmlString([[
<Node2D Width="5">
  <Node.Triggers>
    <DataTrigger Name="Data" Condition="false">
      <ApplyPropertyAction Property="Width" Value="12"/>
    </DataTrigger>
  </Node.Triggers>
</Node2D>]]))
local data = dataHost.Triggers[1]
data:send("DataTrigger.ForceApplyActions")
assert(dataHost.Width == 12, "forced DataTrigger applies its action despite false Condition")
data:send("DataTrigger.RevokeForceApplyActions")
assert(dataHost.Width == 5, "revoking force restores the underlying property")
dataHost:clear()

print("PASS: core trigger attachment, property, timer, message-source, and DataTrigger semantics")
