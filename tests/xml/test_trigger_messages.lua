local core = require "orca.core"
require "orca.UIKit"
local fs = require "orca.filesystem"

local root = assert(fs.loadObjectFromXmlString([[
<Node2D>
  <Node.Triggers>
    <MessageTrigger Message="Node.RightButtonUp">
      <Button.Click Routing="Tunneling" Target="Scope/Gesture"/>
    </MessageTrigger>
    <MessageTrigger Message="Button.Click" MessageSource="Scope/Gesture" SetMessageHandled="false">
      <Setter Property="Width" Value="111"/>
    </MessageTrigger>
  </Node.Triggers>
  <Node2D Name="Scope" IsFocusScope="true">
    <Node.Triggers>
      <MessageTrigger Message="Node.FocusEnteredScope"><Setter Property="Opacity" Value="0.5"/></MessageTrigger>
      <MessageTrigger Message="Node.FocusLeftScope"><Setter Property="Opacity" Value="1"/></MessageTrigger>
      <MessageTrigger Message="Button.Click" MessageSource=""><Setter Target=".." Property="Height" Value="222"/></MessageTrigger>
    </Node.Triggers>
    <Node2D Name="Gesture" Components="InputManipulator" ClickCount="2" HoldInterval="0" SendIntermediateClicks="true">
      <Node.Triggers>
        <MessageTrigger Message="Button.Click"><Setter Property="Visible" Value="false"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.IntermediateClick"><Setter Property="Width" Value="10"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.MultiClick" Argument="clickCount" Equals="2"><Setter Property="Width" Value="20"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.PanMoved" Argument="x" Equals="22"><Setter Property="Width" Value="30"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.PanFinished"><Setter Property="Height" Value="40"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.KeyNavigationStarted"><Setter Property="Opacity" Value="0.5"/></MessageTrigger>
        <MessageTrigger Message="InputManipulator.KeyNavigationFinished"><Setter Property="Opacity" Value="0.25"/></MessageTrigger>
        <MessageTrigger Message="PropertyAnimation.Completed" Argument="Property" Equals="Width"><Setter Property="Height" Value="60"/></MessageTrigger>
      </Node.Triggers>
    </Node2D>
  </Node2D>
  <ListBox Name="List">
    <Node.Triggers>
      <MessageTrigger Message="ListBox.ItemVisible"><Setter Property="Opacity" Value="0.5"/></MessageTrigger>
      <MessageTrigger Message="ListBox.ItemHidden"><Setter Property="Opacity" Value="0.25"/></MessageTrigger>
      <MessageTrigger Message="Node2D.ScrollStarted"><Setter Property="Width" Value="80"/></MessageTrigger>
      <MessageTrigger Message="Node2D.Scrolled"><Setter Property="Height" Value="40"/></MessageTrigger>
      <MessageTrigger Message="Node2D.ScrollFinished"><Setter Property="Visible" Value="false"/></MessageTrigger>
    </Node.Triggers>
  </ListBox>
</Node2D>]]))

local gesture = root:findChild("Gesture", true)
local scope = root:findChild("Scope", false)
local list = root:findChild("List", false)
root:send("Node.RightButtonUp")
assert(root.Width == 111 and root.Height == 222 and gesture.Visible,
       "tunneling starts at the root and stops at the first handling ancestor")
gesture:setFocus()
core.flushQueue()
assert(scope.Opacity == 0.5)
for click = 1, 2 do
  gesture:send("Node.LeftButtonDown")
  gesture:send("Node.LeftButtonUp")
  assert(gesture.Width == click * 10, "count consecutive clicks")
end
gesture:send("Node.LeftButtonDown")
gesture:send("Node.LeftButtonDragged", {x=22})
gesture:send("Node.LeftButtonUp")
assert(gesture.Width == 30 and gesture.Height == 40, "a pan suppresses the click")
gesture:send("Node.KeyDown", {keyCode=130})
assert(gesture.Opacity == 0.5)
gesture:send("Node.KeyUp", {keyCode=130})
assert(gesture.Opacity == 0.25)
list:setFocus()
core.flushQueue()
assert(scope.Opacity == 1, "focus left the scope")
gesture:doTween("Node.Width", 0, "Linear", "InOut", 70)
core.flushQueue()
assert(gesture.Width == 70 and gesture.Height == 60, "completion identifies the animated property")
local rows = core.DataObject {}
local record = rows + core.DataObject { Name = "row" }
list.ItemsSource = rows
core.flushQueue()
assert(list.Opacity == 0.5, "a generated row became live")
record:removeFromParent()
core.flushQueue()
assert(list.Opacity == 0.25, "a generated row was released")
list.ContentOffset = {x=0, y=-10}
core.flushQueue()
assert(list.Width == 80 and list.Height == 40 and not list.Visible, "programmatic scroll lifecycle")
root:clear()
print("PASS: tunneling, gestures, focus scopes, tween, list rows and scrolling")
