require "orca.core"
require "orca.UIKit"
local filesystem = require "orca.filesystem"

local screen = filesystem.loadObjectFromXmlString([[
<Screen Width="400" Height="240" ResizeMode="NoResize">
  <PageHost Name="Host">
    <Node.Triggers>
      <MessageTrigger Message="PageHost.NavigationStarted"><Setter Property="Width" Value="80"/></MessageTrigger>
      <MessageTrigger Message="PageHost.NavigationFinished"><Setter Property="Height" Value="40"/></MessageTrigger>
    </Node.Triggers>
    <Page Name="Alpha" Path="/alpha">
      <Node.Triggers>
        <MessageTrigger Message="Page.Activated"><Setter Property="Opacity" Value="0.75"/></MessageTrigger>
        <MessageTrigger Message="Page.Deactivated"><Setter Property="Opacity" Value="0.25"/></MessageTrigger>
      </Node.Triggers>
    </Page>
    <Page Name="Beta" Path="/beta" />
  </PageHost>
  <PrefabView2D Name="Prefab" Prefab="tests/fixtures/navigation/Game.xml">
    <Node.Triggers>
      <MessageTrigger Message="PrefabView2D.LoadCompleted" Argument="Succeeded" Equals="true">
        <Setter Property="Opacity" Value="0.5"/>
      </MessageTrigger>
    </Node.Triggers>
  </PrefabView2D>
</Screen>]])
assert(screen, "page message fixture loads")
local host = screen:findChild("Host", true)
local alpha = screen:findChild("Alpha", true)
local beta = screen:findChild("Beta", true)
local prefab = screen:findChild("Prefab", true)
host:send("Node.ViewDidLoad")
assert(alpha.Visible and not beta.Visible, "first page activates at host startup")
assert(alpha.Opacity == 0.75 and host.Width == 80 and host.Height == 40, "navigation and activation messages")

host:send("PageHost.NavigateToPage", { URL = "/beta" })
assert(beta.Visible and not alpha.Visible, "navigation deactivates the old page and activates the destination")
assert(alpha.Opacity == 0.25, "previous page receives Deactivated")
host:send("PageHost.NavigateBack")
assert(alpha.Visible and not beta.Visible, "back navigation restores the previous page")

prefab:send("Node.LoadView")
local loaded = prefab:findChild("GamePage", true)
assert(loaded and loaded.className == "Page", "PrefabView2D attaches loaded prefab content")
assert(prefab.Opacity == 0.5, "LoadCompleted carries the success flag")

local popup = assert(filesystem.loadObjectFromXmlString([[
<Popup Width="120" Height="80" ResizeMode="NoResize">
  <Node.Triggers>
    <MessageTrigger Message="Popup.BroughtToFront"><Setter Property="Width" Value="130"/></MessageTrigger>
    <MessageTrigger Message="Popup.SentToBack"><Setter Property="Width" Value="140"/></MessageTrigger>
  </Node.Triggers>
</Popup>]]))
screen:send("Screen.SetModalObject", { Target = popup })
assert(popup.Width == 130, "the front popup receives BroughtToFront")
popup:send("Popup.ClosePopup")
assert(popup.Width == 140, "closing the front popup sends SentToBack")
screen:clear()
print("PASS: page lifecycle, PageHost navigation, and prefab load completion path")
