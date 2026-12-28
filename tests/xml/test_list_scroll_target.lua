local core = require "orca.core"
local ui = require "orca.UIKit"
local fs = require "orca.filesystem"

local screen = ui.Screen { Width=240, Height=240, ResizeMode="NoResize" }
for _, direction in ipairs { "Vertical", "Horizontal" } do
  local list = assert(fs.loadObjectFromXmlString(([[
  <ListBox Width="120" Height="120" Direction="%s" OverflowX="Scroll" OverflowY="Scroll">
    <Node.Triggers>
      <MessageTrigger Message="ListBox.TargetChanged" Argument="ItemIndex" Equals="2">
        <Setter Property="Opacity" Value="0.5"/>
      </MessageTrigger>
    </Node.Triggers>
  </ListBox>]]):format(direction)))
  local rows = core.DataObject {}
  for i = 1, 5 do rows:addChild(core.DataObject { Name = "row" .. i }) end
  list.SelectedItemIndex = 1
  list.ItemTemplate = ui.TextBlock { Width=60, Height=60, Text="row" }
  list.ItemsSource = rows
  screen:addChild(list)
  local targetArgs
  list.TargetChanged = function(_, args) targetArgs = args end
  core.flushQueue()
  screen:UpdateLayout(screen.Width, screen.Height)
  assert(list.SelectedValue == "row2" and list.SelectedItemIndex == 1, "selection before rows exist")
  local function offset()
    return direction == "Vertical" and list.ContentOffset.Y or list.ContentOffset.X
  end
  list:send("ListBox.ScrollToItem", {Value="row3"})
  core.flushQueue()
  assert(list.TargetIndex == 2 and list.Opacity == 0.5 and targetArgs.ItemIndex == 2 and targetArgs.Index == 2,
         "a typed target change reports ItemIndex")
  assert(offset() == -90, "center the middle row on the stacking axis")
  list.Opacity = 1
  list:send("ListBox.ScrollToItem", {Value="row3"})
  core.flushQueue()
  assert(list.Opacity == 1, "same target does not send a second change")
  list.CenterSelectedItem = true
  list:send("ListBox.SelectItem", {Value="row5"})
  core.flushQueue()
  assert(list.TargetIndex == 4 and offset() == -180, "selection centers up to the content edge")
  list:send("ListBox.ScrollToItem", {Value="missing"})
  assert(list.TargetIndex == 4 and offset() == -180, "unknown items leave the destination intact")
  screen:clear()
end
print("PASS: ListBox scroll target selection and two-axis centering")
