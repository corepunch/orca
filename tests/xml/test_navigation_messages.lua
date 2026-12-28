local core = require "orca.core"
require "orca.renderer"
local ui = require "orca.UIKit"
local filesystem = require "orca.filesystem"
local system = require "orca.system"

local screen = assert(filesystem.loadObjectFromXmlString([[
<Screen Width="400" Height="240" ResizeMode="NoResize">
  <Input Name="OutsideInput" Width="100" Height="30" Text="" />
  <PageHost Name="Host" ActivePage="Alpha" LoopSubPages="true">
    <Node.Triggers>
      <MessageTrigger Message="PageHost.NavigationStarted"><Setter Property="Width" Value="80"/></MessageTrigger>
      <MessageTrigger Message="PageHost.NavigationFinished"><Setter Property="Height" Value="40"/></MessageTrigger>
    </Node.Triggers>
    <Page Name="Alpha" Path="/alpha">
      <Node.Triggers>
        <MessageTrigger Message="Page.Deactivated"><Setter Property="Opacity" Value="0.25"/></MessageTrigger>
        <MessageTrigger Message="Page.Activated"><Setter Property="Opacity" Value="0.75"/></MessageTrigger>
      </Node.Triggers>
    </Page>
    <Page Name="Beta" Path="/beta" />
  </PageHost>
  <PrefabView2D Name="AsyncPrefab">
    <Node.Triggers>
      <MessageTrigger Message="PrefabView2D.AsynchronousLoadCompleted" Argument="Succeeded" Equals="true">
        <Setter Property="Opacity" Value="0.5"/>
      </MessageTrigger>
      <MessageTrigger Message="PrefabView2D.AsynchronousLoadCompleted" Argument="PrefabTemplate" Equals="tests/fixtures/navigation/Game.xml">
        <Setter Property="Height" Value="42"/>
      </MessageTrigger>
    </Node.Triggers>
  </PrefabView2D>
</Screen>]]))

local host = assert(screen:findChild("Host", true))
local alpha = assert(screen:findChild("Alpha", true))
local beta = assert(screen:findChild("Beta", true))
local prefab = assert(screen:findChild("AsyncPrefab", true))
host:send("Node.ViewDidLoad")
assert(alpha.Visible and not beta.Visible, "PageHost activates its selected initial page")
host:send("PageHost.NavigateNext")
assert(beta.Visible and not alpha.Visible and host.Width == 80 and host.Height == 40,
       "NavigateNext emits the PageHost navigation lifecycle messages")
assert(alpha.Opacity == 0.25, "page navigation emits Deactivated")
host:send("PageHost.NavigateNext")
assert(alpha.Visible and alpha.Opacity == 0.75, "LoopSubPages wraps to the first Page")
beta:send("Page.Navigate")
assert(beta.Visible, "Page.Navigate routes to its PageHost")
host:send("PageHost.NavigatePrevious")
assert(alpha.Visible, "NavigatePrevious selects the prior direct child Page")

local function pump_until(predicate, timeout_ms)
  local deadline = system.getTime() + timeout_ms
  repeat
    local event = system.getMessage()
    if event and not event:is("Window.Paint") then
      system.dispatchMessage(screen, event)
    end
    core.flushQueue()
  until predicate() or system.getTime() >= deadline
  return predicate()
end

prefab:send("PrefabView2D.StartAsynchronousLoad", {
  PrefabTemplate = "tests/fixtures/navigation/Game.xml",
})
assert(not prefab:findChild("GamePage", true), "asynchronous prefab does not attach before completion")
assert(pump_until(function()
  return prefab.Opacity == 0.5 and prefab.Height == 42 and prefab:findChild("GamePage", true) ~= nil
end, 2000), "asynchronous prefab load emits completion and attaches its page")

-- A synchronous replacement cancels an outstanding request and loads normally.
prefab.Opacity = 1
prefab:send("PrefabView2D.StartAsynchronousLoad", { Prefab = "tests/fixtures/navigation/Game.xml" })
prefab.Prefab = "tests/fixtures/navigation/Game.xml"
local previousPage = prefab:findChild("GamePage", true)
core.flushQueue()
local replacement = prefab:findChild("GamePage", true)
assert(replacement and replacement ~= previousPage and prefab.Opacity == 1,
       "a replacement cancels background loading without a stale completion")

local popup = assert(filesystem.loadObjectFromXmlString([[
<Popup Width="120" Height="80" ResizeMode="NoResize">
  <Input Name="PopupInput" Width="100" Height="30" Text="" />
  <Node.Triggers>
    <MessageTrigger Message="Popup.BroughtToFront"><Setter Property="Width" Value="130"/></MessageTrigger>
    <MessageTrigger Message="Popup.SentToBack"><Setter Property="Height" Value="90"/></MessageTrigger>
    <MessageTrigger Message="Popup.OverlayGainedFocus"><Setter Property="Width" Value="135"/></MessageTrigger>
    <MessageTrigger Message="Popup.OverlayLostFocus"><Setter Property="Width" Value="137"/></MessageTrigger>
    <MessageTrigger Message="Node.FocusEnteredScope"><Setter Property="Height" Value="77"/></MessageTrigger>
    <MessageTrigger Message="Popup.InputOutside"><Setter Property="Width" Value="140"/></MessageTrigger>
  </Node.Triggers>
</Popup>]]))
screen:send("Screen.SetModalObject", { Target = popup })
assert(popup.Width == 130, "modal popup emits BroughtToFront")
local popupInput = assert(popup:findChild("PopupInput", true))
local outsideInput = assert(screen:findChild("OutsideInput", true))
assert(popup.IsFocusScope, "modal popup becomes a focus scope")
outsideInput:setFocus()
core.flushQueue()
popupInput:setFocus()
core.flushQueue()
assert(popupInput:isFocused(), "popup input receives focus")
assert(pump_until(function() return popup.Height == 77 end, 1000),
       "modal popup receives Node.FocusEnteredScope")
assert(pump_until(function() return popup.Width == 135 end, 1000),
       "popup focus scope emits OverlayGainedFocus")
outsideInput:setFocus()
assert(pump_until(function() return popup.Width == 137 end, 1000),
       "popup focus scope emits OverlayLostFocus")
system.dispatchMessage { target = screen, message = "LeftButtonDown", x = 390, y = 230 }
core.flushQueue()
assert(popup.Width == 140, "click outside modal popup emits InputOutside")
popup:send("Popup.ClosePopup")
assert(popup.Height == 90, "closing popup emits SentToBack")

screen:clear()
core.flushQueue()
print("PASS: PageHost navigation, popup focus, and asynchronous prefab messages")
