local core = require "orca.core"
local ui = require "orca.UIKit"
local fs = require "orca.filesystem"

local screen = ui.Screen { Width=240, Height=240, ResizeMode="NoResize" }
for _, direction in ipairs { "Vertical", "Horizontal" } do
  local list = assert(fs.loadObjectFromXmlString(([[
  <ListBox Width="120" Height="120" Direction="%s" OverflowX="Scroll" OverflowY="Scroll">
    <Node.Triggers>
      <MessageTrigger Message="ListBox.TargetChanged" Argument="Index" Equals="2">
        <Setter Property="Opacity" Value="0.5"/>
      </MessageTrigger>
    </Node.Triggers>
  </ListBox>]]):format(direction)))
  local rows = core.DataObject {}
  for i = 1, 5 do rows:addChild(core.DataObject { Name = "row" .. i }) end
  list.ItemTemplate = ui.TextBlock { Width=60, Height=60, Text="row" }
  list.ItemsSource = rows
  screen:addChild(list)
  core.flushQueue()
  screen:UpdateLayout(screen.Width, screen.Height)
  local function offset()
    return direction == "Vertical" and list.ContentOffset.Y or list.ContentOffset.X
  end
  list:send("ListBox.ScrollToItem", {Value="row3"})
  core.flushQueue()
  assert(list.TargetIndex == 2 and list.Opacity == 0.5, "a typed target change reports its index")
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
