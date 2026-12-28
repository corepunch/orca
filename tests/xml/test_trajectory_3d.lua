local core = require "orca.core"
require "orca.renderer"
require "orca.UIKit"
require "orca.SceneKit"
local fs = require "orca.filesystem"
local system = require "orca.system"

local screen = assert(fs.loadObjectFromXmlString([[
<Screen Width="320" Height="200" ResizeMode="NoResize">
  <Viewport3D Width="300" Height="180" TrajectoryTarget="Scene/Path">
    <Scene Name="Scene">
      <TrajectoryList3D Name="Path" DragDistance="100" Spacing="4">
        <TrajectoryList3D.Trajectory>
          <Trajectory>
            <TrajectoryPoint Position="-4 0 0"/>
            <TrajectoryPoint Position="0 0 0"/>
            <TrajectoryPoint Position="0 0 4"/>
          </Trajectory>
        </TrajectoryList3D.Trajectory>
        <Node.Triggers>
          <MessageTrigger Message="TrajectoryList3D.TargetChanged" Argument="Index" Equals="1">
            <Setter Property="Opacity" Value="0.5"/>
          </MessageTrigger>
        </Node.Triggers>
        <Node3D Name="A"/>
        <Node3D Name="B"/>
        <Node3D Name="C"/>
      </TrajectoryList3D>
      <TrajectoryList3D Name="LinearCurveProbe">
        <TrajectoryList3D.Trajectory>
          <Trajectory>
            <TrajectoryPoint Position="0 0 0"/>
            <TrajectoryPoint Position="1 0 0"/>
            <TrajectoryPoint Position="1 0 3"/>
            <TrajectoryPoint Position="3 0 3"/>
          </Trajectory>
        </TrajectoryList3D.Trajectory>
        <Node3D Name="LinearProbe"/>
      </TrajectoryList3D>
      <TrajectoryList3D Name="SmoothCurveProbe">
        <TrajectoryList3D.Trajectory>
          <Trajectory Interpolation="CatmullRom">
            <TrajectoryPoint Position="0 0 0"/>
            <TrajectoryPoint Position="1 0 0"/>
            <TrajectoryPoint Position="1 0 3"/>
            <TrajectoryPoint Position="3 0 3"/>
          </Trajectory>
        </TrajectoryList3D.Trajectory>
        <Node3D Name="SmoothProbe"/>
      </TrajectoryList3D>
    </Scene>
  </Viewport3D>
</Screen>]]))
local list = assert(screen:findChild("Path", true))
local function pointer(message, x)
  system.dispatchMessage { target=screen, message=message, x=x, y=50 }
end
screen:UpdateLayout(320, 200)
assert(list.Trajectory, "path loaded")
pointer("LeftButtonDown", 190)
pointer("LeftButtonDragged", 115)
assert(list.SelectedItemIndex == 0.75 and list.Opacity == 1, "continuous drag precedes target selection")
pointer("LeftButtonUp", 115)
core.flushQueue()
assert(list.TargetIndex == 1 and list.SelectedItemIndex == 1 and list.Opacity == 0.5, "release selects a target")
screen:UpdateLayout(320, 200)
local linearProbe = assert(screen:findChild("LinearProbe", true))
local smoothProbe = assert(screen:findChild("SmoothProbe", true))
assert(linearProbe.Matrix.V12 ~= smoothProbe.Matrix.V12 or
       linearProbe.Matrix.V14 ~= smoothProbe.Matrix.V14,
       "Catmull-Rom interpolation changes the arc-length midpoint on a bent path")
local middle = list:findChild("B")
assert(middle.CalculatedOffset == 0.5, "target is centered")
local first, last = list:findChild("A"), list:findChild("C")
assert(first.Matrix.V12 == -4 and last.Matrix.V14 == 4,
       "equal path distances put the first child on X and the last on Z")
pointer("LeftButtonDown", 200)
pointer("LeftButtonDragged", 120)
pointer("PointerCancel", 120)
assert(list.SelectedItemIndex == 1, "cancel restores the prior 3D position")
list:send("TrajectoryList3D.ScrollToItem", {Index=9})
assert(list.TargetIndex == 2, "bounded list stops at the last item")
list.Looping = true
system.dispatchMessage {target=screen, message="KeyDown", key=131}
assert(list.TargetIndex == 0, "keyboard navigation wraps a looping list")
screen:clear()
print("PASS: SceneKit trajectory dragging, target selection, cancellation and looping")
