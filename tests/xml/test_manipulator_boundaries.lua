local core = require "orca.core"
require "orca.UIKit"
local fs = require "orca.filesystem"
local system = require "orca.system"

local screen = assert(fs.loadObjectFromXmlString([[
<Screen Width="240" Height="140" ResizeMode="NoResize">
  <Node2D Name="Container">
    <Node2D Name="Pad" Components="InputManipulator" Width="100" Height="100"
            HoldInterval="0" PanEnabled="false">
      <Node.Triggers>
        <MessageTrigger Message="InputManipulator.ClickEnter"><Setter Property="Opacity" Value="0.5"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.ClickLeave"><Setter Property="Opacity" Value="1"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.Click"><Setter Property="ClickInterval" Value="1"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.ClickCanceled"><Setter Property="ClickInterval" Value="2"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.PanStarted"><Setter Target=".." Property="Opacity" Value="0.25"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.PanLeft" Argument="x" Equals="200"><Setter Target=".." Property="Opacity" Value="0.5"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.PanEntered"><Setter Target=".." Property="Opacity" Value="0.75"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.PanFinished"><Setter Target=".." Property="Opacity" Value="1"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.PanCanceled"><Setter Target=".." Property="Opacity" Value="0"/></MessageTrigger>
      </Node.Triggers>
    </Node2D>
  </Node2D>
</Screen>]]))
local container = screen:findChild("Container", false)
local pad = container:findChild("Pad", false)
screen:UpdateLayout(screen.Width, screen.Height)
local function point(message, x)
  system.dispatchMessage { target = screen, message = message, x = x, y = 30 }
  core.flushQueue()
end

point("LeftButtonDown", 40)
assert(pad.Opacity == 0.5, "a press enters the click region")
point("LeftButtonDragged", 200)
assert(pad.Opacity == 1, "leaving the region ends the inside state")
point("LeftButtonDragged", 30)
assert(pad.Opacity == 0.5, "a captured press may re-enter")
point("LeftButtonUp", 30)
assert(pad.Opacity == 1 and pad.ClickInterval == 1, "release inside leaves and clicks")
point("LeftButtonDown", 30)
point("LeftButtonUp", 200)
assert(pad.ClickInterval == 2 and pad.Opacity == 1, "release outside cancels even without a drag")

pad.PanEnabled = true
point("LeftButtonDown", 30)
point("LeftButtonDragged", 34)
assert(container.Opacity == 1, "movement below the 5 pixel threshold remains a click")
point("LeftButtonDragged", 37)
assert(container.Opacity == 0.25, "pan starts after crossing the recognition threshold")
point("LeftButtonDragged", 200)
assert(container.Opacity == 0.5, "captured pan reports the exit coordinates")
point("LeftButtonDragged", 30)
assert(container.Opacity == 0.75, "a pan re-enters the node")
point("LeftButtonUp", 30)
assert(container.Opacity == 1 and pad.ClickInterval == 2, "the pan consumes the click")
point("LeftButtonDown", 30)
point("LeftButtonDragged", 37)
point("PointerCancel", 30)
assert(container.Opacity == 0, "pointer cancellation cancels pan tracking")
screen:clear()
print("PASS: captured click and pan boundaries")
