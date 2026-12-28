local core = require "orca.core"
require "orca.renderer"
require "orca.UIKit"
local filesystem = require "orca.filesystem"
local system = require "orca.system"

local screen = filesystem.loadObjectFromXmlString([[
<Screen Width="240" Height="160" ResizeMode="NoResize">
  <Node2D Name="Container">
    <TextBlock Name="Timed" Visible="true">
      <Node.Triggers>
        <OnTimerTrigger Interval="40">
          <Setter Property="Visible" Value="false" />
        </OnTimerTrigger>
      </Node.Triggers>
    </TextBlock>
  </Node2D>
</Screen>]])
assert(screen, "timer trigger XML loads")
local target = screen:findChild("Timed", true)
assert(target and target.Visible, "timer target starts visible")

local heartbeat = core.Timer { Tick = function() end }
local heartbeat_id = heartbeat:setTimer(5)
local function pump_until(predicate, timeout_ms)
  local deadline = system.getTime() + timeout_ms
  repeat
    local event = system.getMessage()
    if event and not event:is("Window.Paint") then
      system.dispatchMessage(screen, event)
    end
  until predicate() or system.getTime() >= deadline
end

-- Deactivation before the first deadline must stop the trigger timer.
local container = screen:findChild("Container", false)
container:removeFromParent()
pump_until(function() return false end, 100)
assert(target.Visible, "detached timer trigger does not fire")

screen:addChild(container)
target.Triggers[1].Interval = 10
pump_until(function() return not target.Visible end, 1000)
assert(not target.Visible, "reattached timer trigger fires its action")
local drag = assert(filesystem.loadObjectFromXmlString([[
<Node2D Components="InputManipulator" DragEnabled="true" HoldInterval="5">
  <Node.Triggers>
    <MessageTrigger Message="InputManipulator.DragAndDropStarted"><Setter Property="Width" Value="12"/></MessageTrigger>
    <MessageTrigger Message="InputManipulator.DragAndDropMoved"><Setter Property="Height" Value="34"/></MessageTrigger>
    <MessageTrigger Message="InputManipulator.DragAndDropFinished"><Setter Property="Opacity" Value="0.5"/></MessageTrigger>
  </Node.Triggers>
</Node2D>]]))
screen:addChild(drag)
drag:send("Node.LeftButtonDown")
pump_until(function() return drag.Width == 12 end, 1000)
assert(drag.Width == 12, "hold recognizes a drag")
drag:send("Node.LeftButtonDragged", {x=20, y=12})
drag:send("Node.LeftButtonUp", {x=20, y=12})
assert(drag.Height == 34 and drag.Opacity == 0.5, "move and release complete the drag")
heartbeat:cancelTimer(heartbeat_id)
screen:clear()
core.flushQueue()
print("PASS: OnTimerTrigger activation, detachment, and reactivation")
