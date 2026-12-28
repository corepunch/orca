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
<TrajectoryListBox Width="300" Height="240" OverflowY="Scroll" ItemSpacing="70" TrajectoryRadius="160">
  <Node.Triggers>
    <MessageTrigger Message="TrajectoryListBox.TargetChanged">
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
test.expect_eq(trajectory.TargetIndex, 11, "trajectory scrolling moves the final row to the cursor")
core.flushQueue()
test.expect_eq(trajectory.Opacity, 0.75, "a real TargetChanged trigger fires after scrolling")
screen:UpdateLayout(screen.Width, screen.Height)
system.dispatchMessage { target = screen, message = "LeftButtonDown", x = 150, y = 120 }
system.dispatchMessage { target = screen, message = "LeftButtonUp", x = 150, y = 120 }
test.expect(trajectory.SelectedItem == source:findChild("record-12", false), "tapping the visible trajectory row selects its data object")
print("PASS: scroll snapping and trajectory list layout")
