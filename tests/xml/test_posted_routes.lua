local core = require "orca.core"
require "orca.UIKit"
local fs = require "orca.filesystem"

local function routed_case(routing)
  local root = assert(fs.loadObjectFromXmlString(([[
<Node2D Width="10" Height="10" Opacity="0.1">
  <Node.Triggers>
    <MessageTrigger Message="Node.RightButtonUp">
      <Button.Click Mode="Post" Routing="%s" Target="Parent/Leaf"/>
    </MessageTrigger>
    <MessageTrigger Message="Button.Click" MessageSource="" SetMessageHandled="false">
      <Setter Property="Width" Value="101"/>
    </MessageTrigger>
  </Node.Triggers>
  <Node2D Name="Parent" Width="20" Height="20" Opacity="0.2">
    <Node.Triggers>
      <MessageTrigger Message="Button.Click" MessageSource="" SetMessageHandled="false">
        <Setter Property="Height" Value="202"/>
      </MessageTrigger>
    </Node.Triggers>
    <Node2D Name="Leaf" Width="30" Height="30" Opacity="0.3">
      <Node.Triggers>
        <MessageTrigger Message="Button.Click" SetMessageHandled="false">
        <Setter Property="Opacity" Value="0.5"/>
        </MessageTrigger>
      </Node.Triggers>
    </Node2D>
  </Node2D>
</Node2D>]]):format(routing)))
  local parent, leaf = root:findChild("Parent", false), root:findChild("Leaf", true)
  root:send("Node.RightButtonUp")
  core.flushQueue()
  return root, parent, leaf
end

local direct, directParent, directLeaf = routed_case("Direct")
assert(direct.Width == 10 and directParent.Height == 20 and directLeaf.Opacity == 0.5,
  "posted Direct dispatch reaches only its target")

local bubbling, bubbleParent, bubbleLeaf = routed_case("Bubbling")
assert(bubbling.Width == 101 and bubbleParent.Height == 202 and bubbleLeaf.Opacity == 0.5,
  "posted Bubbling dispatch keeps the source and visits target ancestors")

local tunnel, tunnelParent, tunnelLeaf = routed_case("Tunneling")
assert(tunnel.Width == 101 and tunnelParent.Height == 202 and tunnelLeaf.Opacity == 0.5,
  "posted Tunneling dispatch visits ancestors before the target")

local both, bothParent, bothLeaf = routed_case("TunnelingBubbling")
assert(both.Width == 101 and bothParent.Height == 202 and bothLeaf.Opacity == 0.5,
  "posted TunnelingBubbling dispatch includes both phases")

-- Omitted Routing retains the historic queued-message bubbling behavior.
local default = assert(fs.loadObjectFromXmlString([[
<Node2D Width="1">
  <Node.Triggers>
    <MessageTrigger Message="Node.RightButtonUp">
      <Button.Click Mode="Post" Target="Child"/>
    </MessageTrigger>
    <MessageTrigger Message="Button.Click" MessageSource=""><Setter Property="Width" Value="77"/></MessageTrigger>
  </Node.Triggers>
  <Button Name="Child"/>
</Node2D>]]))
default:send("Node.RightButtonUp")
core.flushQueue()
assert(default.Width == 77, "posted explicit-target messages bubble by default")

local callbackRoot = assert(fs.loadObjectFromXmlString([[
<Node2D Name="Root">
  <Node.Triggers><MessageTrigger Message="Node.RightButtonUp"><Button.Click Mode="Post" Target="Child"/></MessageTrigger></Node.Triggers>
  <Button Name="Child"/>
</Node2D>]]))
local callbackChild = callbackRoot:findChild("Child", false)
local callbackSender
callbackChild.Click = function(_, _, sender) callbackSender = sender end
callbackRoot:send("Node.RightButtonUp")
core.flushQueue()
assert(callbackSender == callbackChild, "queued dispatch preserves the original message source for async callbacks")

local function handled_case(routing)
  local root = assert(fs.loadObjectFromXmlString(([[
<Node2D Width="1">
  <Node.Triggers>
    <MessageTrigger Message="Node.RightButtonUp">
      <Button.Click Mode="Post" Routing="%s" Target="Parent/Leaf"/>
    </MessageTrigger>
    <MessageTrigger Message="Button.Click" MessageSource="" SetMessageHandled="false">
      <Setter Property="Width" Value="11"/>
    </MessageTrigger>
  </Node.Triggers>
  <Node2D Name="Parent" Height="2">
    <Node.Triggers><MessageTrigger Message="Button.Click" MessageSource=""><Setter Property="Height" Value="22"/></MessageTrigger></Node.Triggers>
    <Node2D Name="Leaf" Opacity="0.25">
      <Node.Triggers><MessageTrigger Message="Button.Click"><Setter Property="Opacity" Value="0.5"/></MessageTrigger></Node.Triggers>
    </Node2D>
  </Node2D>
</Node2D>]]):format(routing)))
  root:send("Node.RightButtonUp")
  core.flushQueue()
  return root, root:findChild("Parent", false), root:findChild("Leaf", true)
end
local tunnelHandled, tunnelStopParent, tunnelStopLeaf = handled_case("Tunneling")
assert(tunnelHandled.Width == 11 and tunnelStopParent.Height == 22 and tunnelStopLeaf.Opacity == 0.25,
  "a handled tunnel ancestor stops delivery before the target")
local bubbleHandled, bubbleStopParent, bubbleStopLeaf = handled_case("Bubbling")
assert(bubbleHandled.Width == 1 and bubbleStopParent.Height == 2 and bubbleStopLeaf.Opacity == 0.5,
  "bubbling reaches the target before a handled ancestor")

local contextRoot = assert(fs.loadObjectFromXmlString([[
<Node2D>
  <Node.Triggers>
    <MessageTrigger Message="Node.RightButtonUp">
      <PageHost.NavigateToPage Mode="Post" Target="Host" URL="/alpha" Routing="Direct"/>
    </MessageTrigger>
  </Node.Triggers>
  <PageHost Name="Host"><Page Name="Alpha" Path="/alpha"/></PageHost>
</Node2D>]]))
local page = contextRoot:findChild("Alpha", true)
local first, second = core.DataObject {Name="first"}, core.DataObject {Name="second"}
contextRoot.DataContext = first
contextRoot:send("Node.RightButtonUp")
contextRoot.DataContext = second
core.flushQueue()
assert(page.DataContext == first, "the queued payload retains the sender's context at post time")
contextRoot:send("Node.RightButtonUp")
core.flushQueue()
assert(page.DataContext == second, "reusing an action inherits the new sender context")
contextRoot:clear()
print("PASS: queued message routing and inherited payload lifetime")
