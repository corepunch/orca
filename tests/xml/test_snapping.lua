local test = require "orca.test"
local core = require "orca.core"
local system = require "orca.system"
local ui = require "orca.UIKit"
local fs = require "orca.filesystem"

local function animate_until(node, predicate)
  local deadline = system.getTime() + 500
  while not predicate() and system.getTime() < deadline do
    system.sleep(8)
    node:send("Object.Animate")
  end
end

local screen = ui.Screen { Width = 360, Height = 640, ResizeMode = "NoResize" }
local commandView = screen + ui.Node2D {
  Width = 200, Height = 100, OverflowX = "Scroll", OverflowY = "Scroll"
}
commandView:addChild(ui.Node2D { Width = 620, Height = 340 })
screen:UpdateLayout(screen.Width, screen.Height)
assert(commandView.StepMultiplier == 0.25 and math.abs(commandView.MinZoom - 0.2) < 0.001 and
       commandView.MaxZoom == 6 and not commandView.Scrolling)
commandView:send("Node2D.SetScroll", { ScrollPosition = { X=15, Y=20 } })
assert(commandView.ContentOffset.X == -15 and commandView.ScrollPosition.Y == 20)
local function target(message, x, y, args)
  commandView:send("Node2D." .. message, args or {})
  assert(commandView.ScrollTargetPosition.X == x and commandView.ScrollTargetPosition.Y == y, message)
end
target("ScrollRight", 65, 20)
target("ScrollDown", 65, 45)
target("ScrollLeft", 15, 45)
target("ScrollUp", 15, 20)
target("ScrollPageDown", 15, 120)
target("ScrollPageUp", 15, 20)
target("ScrollEnd", 420, 240)
target("ScrollHome", 0, 0)
target("SetScrollTarget", 50, 80, { ScrollTarget = { X=50, Y=80 } })
assert(commandView.Scrolling, "commands animate to the requested point")
animate_until(commandView, function() return not commandView.Scrolling end)
assert(commandView.ContentOffset.X == -50 and commandView.ContentOffset.Y == -80)
commandView.ScrollPosition = { X=10, Y=5 }
assert(commandView.ContentOffset.X == -10 and commandView.ContentOffset.Y == -5)
commandView:removeFromParent()

local node = screen + ui.Node2D {
  Width = 300, Height = 120, OverflowY = "Scroll", SnapPoints = "0, -100, -200",
}
node:addChild(ui.Node2D { Width = 300, Height = 320 })
screen:UpdateLayout(screen.Width, screen.Height)
node:send("Node.ScrollWheel", { scrollPhase = "Begin", timestamp = 10 })
node:send("Node.ScrollWheel", { scrollPhase = "Update", deltaY = -70, timestamp = 30 })
node:send("Node.ScrollWheel", { scrollPhase = "End", timestamp = 40 })
animate_until(node, function() return node.ContentOffset.Y == -100 end)
test.expect_eq(node.ContentOffset.Y, -100, "scroll release settles on the nearest configured snap point")
node:send("Node.ScrollWheel", { deltaY = -70 })
animate_until(node, function() return node.ContentOffset.Y == -200 end)
test.expect_eq(node.ContentOffset.Y, -200, "unphased wheel scrolling also settles on a snap point")

local bothAxes = screen + ui.Node2D {
  Width = 300, Height = 120, OverflowX = "Scroll", OverflowY = "Scroll",
  SnapPointsX = "0,-300,-600", SnapPoints = "0,-100,-200",
}
bothAxes:addChild(ui.Node2D { Width = 920, Height = 320 })
screen:UpdateLayout(screen.Width, screen.Height)
bothAxes:send("Node.ScrollWheel", { scrollPhase = "Begin", timestamp = 100 })
bothAxes:send("Node.ScrollWheel", { scrollPhase = "Update", deltaX = -170, deltaY = -130, timestamp = 120 })
bothAxes:send("Node.ScrollWheel", { scrollPhase = "End", timestamp = 130 })
animate_until(bothAxes, function()
  return bothAxes.ContentOffset.X == -300 and bothAxes.ContentOffset.Y == -100
end)
test.expect_eq(bothAxes.ContentOffset.X, -300, "horizontal scrolling settles at its nearest configured snap")
test.expect_eq(bothAxes.ContentOffset.Y, -100, "two-axis scrolling settles vertically in the same gesture")

local horizontal = screen + ui.Node2D {
  Width=300, Height=120, OverflowX="Scroll", SnapPointsX="0,-200,-400",
  ContentOffset={X=0,Y=-15}
}
horizontal:addChild(ui.Node2D {Width=800, Height=250})
screen:UpdateLayout(screen.Width, screen.Height)
horizontal:send("Node.ScrollWheel", {deltaX=-150,deltaY=-50})
test.expect_eq(horizontal.SnapTargetX, -200, "wheel proposes the nearest horizontal stop")
horizontal.SnapTargetX = -400
animate_until(horizontal, function() return horizontal.ContentOffset.X == -400 end)
test.expect_eq(horizontal.ContentOffset.X, -400, "horizontal target can be changed while settling")
test.expect_eq(horizontal.ContentOffset.Y, -15, "disabled vertical axis keeps the authored offset")
horizontal:send("Node.ScrollWheel", {deltaX=135})
horizontal.ContentOffset = {X=-173,Y=-15}
horizontal:send("Object.Animate")
test.expect_eq(horizontal.ContentOffset.X, -173, "a programmatic offset interrupts a pending snap")

local triggerNode = assert(fs.loadObjectFromString([[
<Node2D Width="300" Height="100" OverflowY="Scroll" SnapPoints="0,-100,-200">
  <Node.Triggers>
    <MessageTrigger Message="Node2D.SnapRequest">
      <Setter Property="Opacity" Value="0.75" />
      <Setter Property="SnapTarget" Value="-200" />
    </MessageTrigger>
  </Node.Triggers>
  <Node2D Height="320" />
</Node2D>
]]))
screen:addChild(triggerNode)
screen:UpdateLayout(screen.Width, screen.Height)
triggerNode:send("Object.Start")
triggerNode.ContentOffset = { X = 0, Y = -100 }
triggerNode:send("Node.ScrollWheel", { scrollPhase = "Begin", timestamp = 10 })
triggerNode:send("Node.ScrollWheel", { scrollPhase = "End", timestamp = 40 })
core.flushQueue()
test.expect_eq(triggerNode.Opacity, 0.75, "SnapRequest trigger fires when release chooses a snap target")
animate_until(triggerNode, function() return triggerNode.ContentOffset.Y == -200 end)
test.expect_eq(triggerNode.ContentOffset.Y, -200, "SnapRequest can override a target even when already snapped")

local source = core.DataObject {}
for index = 1, 12 do source:addChild(core.DataObject { Name = "record-" .. index }) end
local trajectory = assert(fs.loadObjectFromString([[
<TrajectoryListBox Width="300" Height="240" OverflowY="Scroll" SelectedItemIndex="3" ItemSpacing="70" TrajectoryRadius="160">
  <Node.Triggers>
    <MessageTrigger Message="TrajectoryListBox.TargetChanged" Argument="ItemIndex" Equals="11">
      <Setter Property="Opacity" Value="0.75" />
    </MessageTrigger>
  </Node.Triggers>
</TrajectoryListBox>
]]))
trajectory.ItemTemplate = ui.TextBlock { Width = 90, Height = 40, Text = "Item" }
trajectory.ItemsSource = source
screen:addChild(trajectory)
trajectory:send("Object.Start")
core.flushQueue()
screen:UpdateLayout(screen.Width, screen.Height)
local rows = {}
for child in trajectory.children do rows[#rows + 1] = child end
test.expect_eq(#rows, 12, "trajectory list creates a retained row for each data item")
test.expect(rows[1].ActualX ~= rows[12].ActualX, "trajectory list lays rows along a curved path")
trajectory:send("Node.ScrollWheel", { deltaY = -770 })
test.expect_eq(trajectory.SelectedItemIndex, 3, "scrolling preserves the authored selected row")
test.expect_eq(trajectory.TargetIndex, 11, "trajectory scrolling moves the final row to the cursor")
core.flushQueue()
test.expect_eq(trajectory.Opacity, 0.75, "a real TargetChanged trigger fires after scrolling")
screen:UpdateLayout(screen.Width, screen.Height)
system.dispatchMessage { target = screen, message = "LeftButtonDown", x = 150, y = 120 }
system.dispatchMessage { target = screen, message = "LeftButtonUp", x = 150, y = 120 }
test.expect(trajectory.SelectedItem == source:findChild("record-12", false), "tapping the visible trajectory row selects its data object")

local pathSource = core.DataObject {}
for index = 1, 3 do pathSource:addChild(core.DataObject { Name = "path-item-" .. index }) end
local authored = assert(fs.loadObjectFromString([[
<TrajectoryListBox Width="300" Height="240" Path="50 50; 150 50; 150 150" ItemSpacing="40" SmoothPath="true" />
]]))
authored.ItemTemplate = ui.TextBlock { Width = 90, Height = 40, Text = "Path item" }
authored.ItemsSource = pathSource
screen:addChild(authored)
authored:send("Object.Start")
core.flushQueue()
screen:UpdateLayout(screen.Width, screen.Height)
local pathRows = {}
for child in authored.children do pathRows[#pathRows + 1] = child end
test.expect_eq(#pathRows, 3, "authored 2D trajectory creates retained rows")
test.expect(math.abs(pathRows[1].ActualX + pathRows[1].ActualWidth * 0.5 - 150) < 0.01 and
             math.abs(pathRows[1].ActualY + pathRows[1].ActualHeight * 0.5 - 50) < 0.01,
             "authored 2D path places its centered row at the path midpoint")
test.expect(pathRows[2].ActualX + pathRows[2].ActualWidth * 0.5 > 150.1,
             "SmoothPath bends rows along the Catmull-Rom curve")
print("PASS: scroll snapping and trajectory list layout")
