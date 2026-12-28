local core = require "orca.core"
local system = require "orca.system"
local fs = require "orca.filesystem"
local ui = require "orca.UIKit"

assert(ui.Node2D {Zoom=8, MaxZoom=10}.Zoom == 8, "initial zoom respects the authored bounds")
assert(fs.loadObjectFromXmlString('<Node2D Zoom="0.5" MinZoom="0.25"/>').Zoom == 0.5)
assert(ui.Node2D {Zoom=12, MaxZoom=10}.Zoom == 10, "initial zoom is clamped")

local screen = assert(fs.loadObjectFromXmlString([[
<Screen Width="320" Height="240" ResizeMode="NoResize">
  <Node2D Name="Viewport" Width="140" Height="100" Components="PinchManipulator"
          ZoomEnabled="true" MinZoom="0.5" MaxZoom="3">
    <Node.Triggers>
      <MessageTrigger Message="PinchManipulator.PinchStarted"><Setter Property="Opacity" Value="0.25"/></MessageTrigger>
      <MessageTrigger Message="PinchManipulator.PinchMoved"><Setter Property="Opacity" Value="0.5"/></MessageTrigger>
      <MessageTrigger Message="PinchManipulator.PinchFinished"><Setter Property="Opacity" Value="0.75"/></MessageTrigger>
      <MessageTrigger Message="PinchManipulator.PinchCanceled"><Setter Property="Opacity" Value="1"/></MessageTrigger>
      <MessageTrigger Message="PinchManipulator.PinchMoved" Argument="PinchScale" Equals="2">
        <Setter Target="Content" Property="Opacity" Value="0.75"/>
      </MessageTrigger>
      <MessageTrigger Message="Node2D.ScrollZoomed" Argument="Zoom" Equals="2">
        <Setter Target="Content" Property="Opacity" Value="0.25"/>
      </MessageTrigger>
    </Node.Triggers>
    <Button Name="Content" Width="50" Height="40"/>
  </Node2D>
</Screen>]]))
local view = screen:findChild("Viewport", true)
local content = view:findChild("Content", true)
local function pinch(phase, scale, x, rotation)
  system.dispatchMessage {target=screen, message="Gesture", phase=phase, x=x or 20, y=20,
                          scale=scale or 1, rotation=rotation or 0}
  core.flushQueue()
end
screen:UpdateLayout(320, 240)
pinch("begin")
assert(view.Opacity == 0.25, "pinch routed through a child to its viewport")
pinch("update", 2)
assert(view.Opacity == 0.5 and content.Opacity == 0.75, "thresholded pinch and incremental scale payload")
assert(view.Zoom == 2 and view.ContentOffset.X == -20 and view.ContentOffset.Y == -20, "anchor stays fixed")
screen:UpdateLayout(320, 240)
system.dispatchMessage {target=screen, message="LeftButtonDown", x=70, y=20}
assert(content:isFocused(), "zoomed children are hit at their rendered coordinates")
system.dispatchMessage {target=screen, message="LeftButtonUp", x=70, y=20}
pinch("update", 4, 200)
assert(view.Zoom == 3, "capture continues outside the original viewport and clamps the zoom")
pinch("end", 1, 200)
assert(view.Opacity == 0.75, "gesture finished")
pinch("begin")
pinch("update", 0.99)
assert(view.Opacity == 0.25 and view.Zoom == 3, "a sub-threshold motion preserves the viewport")
pinch("end")
assert(view.Opacity == 1, "release before scale or rotation recognition cancels the pinch")
pinch("update", 0.5)
assert(view.Zoom == 3, "a stray update cannot zoom after release")
pinch("begin")
system.dispatchMessage {target=screen, message="PointerCancel"}
core.flushQueue()
assert(view.Opacity == 1, "platform pointer cancellation releases a captured pinch")
pinch("update", 0.5)
assert(view.Zoom == 3, "a canceled pointer cannot scale the viewport")
view:send("Node2D.ZoomTo", {Zoom=0.1, X=0, Y=0})
assert(view.Zoom == 0.5, "programmatic zoom uses the same bounds")
view.RotationEnabled = true
pinch("begin")
pinch("update", 1, 20, math.pi / 2)
assert(math.abs(view.ContentRotation - 90) < 0.001)
pinch("cancel")
assert(view.Opacity == 1, "gesture canceled")
screen:clear()
print("PASS: anchored pinch, rotation, zoom, hit testing and cancellation")
