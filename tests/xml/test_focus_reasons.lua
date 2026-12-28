local core = require "orca.core"
require "orca.UIKit"
local fs = require "orca.filesystem"

local screen = assert(fs.loadObjectFromXmlString([[
<Screen Width="320" Height="240" ResizeMode="NoResize">
  <Button Name="Outside" Width="100" Height="40"/>
  <Input Name="TabInput" Width="100" Height="30" Text=""/>
  <Button Name="TabTarget" Width="100" Height="40">
    <Node.Triggers>
      <MessageTrigger Message="Node.SetFocus" Argument="FocusReason" Equals="FocusChainNavigation">
        <Setter Property="Width" Value="101"/>
      </MessageTrigger>
    </Node.Triggers>
  </Button>
  <Popup Name="FirstPopup" Width="120" Height="100">
    <Node.Triggers>
      <MessageTrigger Message="Popup.BroughtToFront" Argument="ReasonValue" Equals="Force">
        <Setter Property="Width" Value="121"/>
      </MessageTrigger>
      <MessageTrigger Message="Popup.BroughtToFront" Argument="ReasonValue" Equals="ScopeNextInStack">
        <Setter Property="Width" Value="122"/>
      </MessageTrigger>
      <MessageTrigger Message="Popup.SentToBack" Argument="ReasonValue" Equals="OtherScopeInFront">
        <Setter Property="Height" Value="110"/>
      </MessageTrigger>
      <MessageTrigger Message="Popup.OverlayGainedFocus" Argument="FocusReason" Equals="Force">
        <Setter Property="DialogResult" Value="0.25"/>
      </MessageTrigger>
      <MessageTrigger Message="Popup.OverlayLostFocus" Argument="FocusReason" Equals="Force">
        <Setter Property="DialogResult" Value="0.5"/>
      </MessageTrigger>
      <MessageTrigger Message="Popup.OverlayLostFocus" Argument="FocusReason" Equals="Hidden">
        <Setter Property="DialogResult" Value="0.75"/>
      </MessageTrigger>
      <MessageTrigger Message="Popup.OverlayLostFocus" Argument="FocusReason" Equals="ScopeDetached">
        <Setter Property="DialogResult" Value="0.9"/>
      </MessageTrigger>
    </Node.Triggers>
    <Button Name="PopupOutsideInner" Width="80" Height="30"/>
    <Node2D Name="InnerScope" IsFocusScope="true">
      <Button Name="Inside" Width="80" Height="30">
        <Node.Triggers>
          <MessageTrigger Message="Node.SetFocus" Argument="FocusReason" Equals="Force">
            <Setter Property="Width" Value="81"/>
          </MessageTrigger>
          <MessageTrigger Message="Node.KillFocus" Argument="FocusReason" Equals="Hidden">
            <Setter Property="Height" Value="31"/>
          </MessageTrigger>
          <MessageTrigger Message="Node.KillFocus" Argument="FocusReason" Equals="ScopeDetached">
            <Setter Property="Height" Value="32"/>
          </MessageTrigger>
        </Node.Triggers>
      </Button>
    </Node2D>
  </Popup>
  <Popup Name="SecondPopup" Width="120" Height="100">
    <Node.Triggers>
      <MessageTrigger Message="Popup.BroughtToFront" Argument="ReasonValue" Equals="Force">
        <Setter Property="Width" Value="121"/>
      </MessageTrigger>
      <MessageTrigger Message="Popup.SentToBack" Argument="ReasonValue" Equals="Force">
        <Setter Property="Height" Value="110"/>
      </MessageTrigger>
    </Node.Triggers>
  </Popup>
</Screen>]]))
local outside = assert(screen:findChild("Outside", true))
local first = assert(screen:findChild("FirstPopup", true))
local second = assert(screen:findChild("SecondPopup", true))
local inside = assert(screen:findChild("Inside", true))
local innerSibling = assert(screen:findChild("PopupOutsideInner", true))
local tabInput = assert(screen:findChild("TabInput", true))
local tabTarget = assert(screen:findChild("TabTarget", true))

screen:send("Screen.SetModalObject", { Target = first })
assert(first.Width == 121, "popup front message includes Force reason")
outside:setFocus()
inside:setFocus()
core.flushQueue()
assert(inside.Width == 81 and first.DialogResult == 0.25,
  "focus and overlay gain messages carry the focus reason: inside=" .. tostring(inside.Width) .. " result=" .. tostring(first.DialogResult))
innerSibling:setFocus()
inside:setFocus()
core.flushQueue()
assert(first.Visible and first.DialogResult == 0.25,
  "nested scope transitions do not duplicate popup focus messages")

screen:send("Screen.SetModalObject", { Target = second })
assert(first.Height == 110 and second.Width == 121,
  "popup stack messages include their transition reasons")
second:send("Popup.ClosePopup", { ReturnValue = 0 })
assert(second.Height == 110 and first.Width == 122,
  "closing a popup restores the next scope with its reason")

inside:setFocus()
inside.Visible = false
assert(not inside:isFocused(), "a hidden focused node loses focus")
core.flushQueue()
assert(inside.Height == 31 and math.abs(first.DialogResult - 0.75) < 0.001,
  "hiding the focused node reports focus loss with Hidden reason")

inside.Visible = true
inside:setFocus()
first:removeFromParent()
assert(inside.Height == 32 and math.abs(first.DialogResult - 0.9) < 0.001,
  "detaching a focused popup reports focus loss before its scope is removed")

tabInput:setFocus()
tabInput:send("Node.KeyDown", { keyCode = 9 })
core.flushQueue()
assert(tabTarget:isFocused() and tabTarget.Width == 101,
  "Tab focus navigation reports FocusChainNavigation")

screen:clear()
core.flushQueue()
print("PASS: focus reasons, popup stack payloads, and hidden focus loss")
