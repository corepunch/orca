local core = require "orca.core"
local ui = require "orca.UIKit"
local fs = require "orca.filesystem"
local system = require "orca.system"

local button = ui.Button { Width = 100, Height = 40 }
local entered, left, clicked, canceled = 0, 0, 0, 0
button.Enter = function() entered = entered + 1 end
button.Leave = function() left = left + 1 end
button.Click = function() clicked = clicked + 1 end
button.Cancel = function() canceled = canceled + 1 end
button:send("Node.LeftButtonDown")
button:send("Node.MouseLeave")
button:send("Node.MouseEnter")
button:send("Node.LeftButtonUp")
core.flushQueue()
assert(entered == 2 and left == 2 and clicked == 1 and canceled == 0,
  "button enter and leave track pressed exit and re-entry before click")
button:send("Node.KeyDown", { keyCode = 32 })
button:send("Node.KeyUp", { keyCode = 32 })
core.flushQueue()
assert(clicked == 2, "focused button activates through a complete keyboard press")
local routedButton = ui.Button { Width = 100, Height = 40, X = 0, Y = 200 }
local screen = ui.Screen { Width = 320, Height = 240, ResizeMode = "NoResize" }
screen:addChild(routedButton)
screen:send("Object.Start")
core.flushQueue()
routedButton.Cancel = function() canceled = canceled + 1 end
routedButton.Click = function() clicked = clicked + 1 end
screen:UpdateLayout(screen.Width, screen.Height)
system.dispatchMessage { target = screen, message = "LeftButtonDown", x = routedButton.ActualX + 10, y = routedButton.ActualY + 10 }
system.dispatchMessage { target = screen, message = "LeftButtonDragged", x = 200, y = 220 }
system.dispatchMessage { target = screen, message = "LeftButtonUp", x = 200, y = 220 }
core.flushQueue()
assert(clicked == 2 and canceled == 1,
  "pointer capture delivers outside release and cancels a dragged button press: clicked=" .. clicked .. " canceled=" .. canceled)

screen:clear()

local group = assert(fs.loadObjectFromXmlString([[
<ToggleSwitchGroup SelectedValue="first">
  <Node.Triggers>
    <MessageTrigger Message="ToggleSwitchGroup.Toggled">
      <Setter Property="Opacity" Value="0.6"/>
    </MessageTrigger>
  </Node.Triggers>
  <ToggleSwitch Name="FirstSwitch" Value="first"/>
  <ToggleSwitch Name="SecondSwitch" Value="second"/>
</ToggleSwitchGroup>]]))
group:send("Object.Start")
core.flushQueue()
local first = assert(group:findChild("FirstSwitch", false))
local second = assert(group:findChild("SecondSwitch", false))
assert(first.IsOn and not second.IsOn, "group SelectedValue initializes exclusive switch state")
local turnedOn, turnedOff = false, false
local stateOn, stateOff
first.ToggledOff = function() turnedOff = true end
second.ToggledOn = function() turnedOn = true end
first.StateToggled = function(_, args) stateOff = args.ToggleState end
second.StateToggled = function(_, args) stateOn = args.ToggleState end
second.IsOn = true
core.flushQueue()
assert(group.SelectedValue == "second" and second.IsOn and not first.IsOn,
  "turning on a grouped switch updates selection and turns off its sibling")
assert(math.abs(group.Opacity - 0.6) < 0.001 and turnedOn and turnedOff,
  "toggle group and per-switch state messages fire for a grouped change")
assert(stateOn == 1 and stateOff == 0, "StateToggled carries the integer ToggleState")
group.Opacity = 1
group.SelectedValue = "first"
core.flushQueue()
assert(math.abs(group.Opacity - 0.6) < 0.001, "group event includes changes driven by SelectedValue")
assert(first.IsOn and not second.IsOn, "programmatic group selection synchronizes switches")

local data = core.DataObject {}
data:addChild(core.DataObject { Name = "one" })
data:addChild(core.DataObject { Name = "two" })
screen = ui.Screen { Width = 320, Height = 240, ResizeMode = "NoResize" }
local list = assert(fs.loadObjectFromXmlString([[
<ListBox Width="300" Height="200" ItemNamePrefix="Row-">
  <Node.Triggers>
    <MessageTrigger Message="ListBox.ItemSelected">
      <Setter Property="Opacity" Value="0.4"/>
    </MessageTrigger>
  </Node.Triggers>
</ListBox>]]))
list.ItemTemplate = ui.TextBlock { Width = 300, Height = 60, Text = "row" }
list.ItemsSource = data
local selectedArgs, changedArgs
list.SelectionChanged = function(_, args) changedArgs = args end
list.ItemSelected = function(_, args) selectedArgs = args end
screen:addChild(list)
list:send("Object.Start")
core.flushQueue()
screen:UpdateLayout(screen.Width, screen.Height)
list:send("ListBox.SelectItem", { Value = "two" })
core.flushQueue()
assert(list.SelectedValue == "two" and list.Opacity ~= 0.4,
  "programmatic SelectItem changes selection without a user ItemSelected message")
assert(changedArgs.SelectedItemIndex == 1 and changedArgs.PreviousSelectedItemIndex == 0,
       "SelectionChanged reports both indexes on programmatic selection")
list.SelectedItemIndex = 0
core.flushQueue()
assert(list.SelectedValue == "one" and list.SelectedItemIndex == 0,
       "selecting by index updates the linked value")
local secondRow = assert(list:findChild("Row-two", true))
system.dispatchMessage { target = screen, message = "LeftButtonUp",
  x = secondRow.ActualX + secondRow.ActualWidth * 0.5,
  y = secondRow.ActualY + secondRow.ActualHeight * 0.5 }
core.flushQueue()
assert(math.abs(list.Opacity - 0.4) < 0.001, "user selection posts ListBox.ItemSelected")
assert(selectedArgs.ItemIndex == 1 and selectedArgs.SelectedItemIndex == 1 and
       selectedArgs.PreviousSelectedItemIndex == 0 and list.SelectedItemIndex == 1,
       "ItemSelected reports current and previous indexes")

local checkbox = ui.CheckBox {}
local checkedChanges = 0
checkbox.CheckedChanged = function() checkedChanges = checkedChanges + 1 end
checkbox.IsChecked = true
core.flushQueue()
assert(checkedChanges == 1, "programmatic checkbox state changes post CheckedChanged")

local range = ui.Range { MaximumValue = 10 }
local valueChanges, starts, finishes = 0, 0, 0
range.ValueChanged = function() valueChanges = valueChanges + 1 end
range.ValueChangeStarted = function() starts = starts + 1 end
range.ValueChangeFinished = function() finishes = finishes + 1 end
range.Value = 5
core.flushQueue()
assert(valueChanges == 1 and starts == 0 and finishes == 0,
  "programmatic range changes report ValueChanged without an interactive lifecycle")

screen:clear()
group:clear()
print("PASS: control message producers and commands")
