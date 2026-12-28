local ui = require "orca.UIKit"
local filesystem = require "orca.filesystem"
local system = require "orca.system"
local core = require "orca.core"

local ordered = ui.Slider {Value=7, MaximumValue=20, StepValue=2}
assert(ordered.Value == 8, "initialization order preserves the authored value")
assert(filesystem.loadObjectFromXmlString('<Slider Value="7" MaximumValue="20" StepValue="2"/>').Value == 8)

local screen = assert(filesystem.loadObjectFromXmlString([[
<Screen Width="240" Height="100" ResizeMode="NoResize">
  <Slider Name="Volume" Width="220" Height="40" MinimumValue="0" MaximumValue="20"
          StepValue="2" Value="3">
    <Node.Triggers>
      <MessageTrigger Message="Range.ValueChangeStarted"><Setter Property="Opacity" Value="0.25"/></MessageTrigger>
      <MessageTrigger Message="Range.ValueChanged"><Setter Property="Opacity" Value="0.5"/></MessageTrigger>
      <MessageTrigger Message="Range.ValueChangeFinished"><Setter Property="Opacity" Value="0.75"/></MessageTrigger>
    </Node.Triggers>
  </Slider>
  <ProgressBar Name="Progress" Width="200" Height="12" Progress="0.25" />
</Screen>]]))
local slider = screen:findChild("Volume", true)
local progress = screen:findChild("Progress", true)
assert(slider and progress, "range controls load from XML")
local started, changed, finished = false, false, false
local startValue, oldValue, changedValue, finishValue
slider.ValueChangeStarted = function(_, args) started = true; startValue = args.Value end
slider.ValueChanged = function(_, args)
  changed = true
  oldValue, changedValue = args.OldValue, args.Value
end
slider.ValueChangeFinished = function(_, args) finished = true; finishValue = args.Value end
assert(slider.Value == 4, "initial value snaps to the nearest step from the minimum")
assert(math.abs(slider.NormalizedValue - 0.2) < 0.001, "normalized value tracks the bounded value")
assert(progress.Progress == 0.25, "progress display retains its normalized progress value")
progress.Progress = 1.5
assert(progress.Progress == 1, "progress display clamps to one")

slider.Value = 50
assert(slider.Value == 20 and slider.NormalizedValue == 1, "programmatic updates clamp at the maximum")
slider.Value = 4
core.flushQueue()
slider.Opacity = 1
screen:UpdateLayout(screen.Width, screen.Height)

system.dispatchMessage { target = screen, message = "LeftButtonDown", x = 50, y = 20 }
core.flushQueue()
assert(started and startValue == 4 and slider.Opacity == 0.25,
       "pointer interaction sends ValueChangeStarted to callbacks and XML triggers")
system.dispatchMessage { target = screen, message = "LeftButtonDragged", x = 260, y = 20 }
core.flushQueue()
assert(slider.Value == 20 and changed and changedValue == 20 and oldValue < changedValue and slider.Opacity == 0.5,
       "dragging outside the viewport changes the value and sends callbacks and XML triggers")
system.dispatchMessage { target = screen, message = "LeftButtonUp", x = 260, y = 20 }
core.flushQueue()
assert(finished and finishValue == 20 and slider.Opacity == 0.75,
       "pointer release sends ValueChangeFinished to callbacks and XML triggers")

slider:setFocus()
slider.Value = 10
system.dispatchMessage { target = screen, message = "KeyDown", key = 131 }
assert(slider.Value == 12, "right arrow moves by StepValue (got " .. tostring(slider.Value) .. ")")
system.dispatchMessage { target = screen, message = "KeyDown", key = 151 }
assert(slider.Value == 0, "Home moves to the minimum")
system.dispatchMessage { target = screen, message = "KeyDown", key = 152 }
assert(slider.Value == 20, "End moves to the maximum")
system.dispatchMessage { target = screen, message = "LeftButtonDown", x = 50, y = 20 }
system.dispatchMessage { target = screen, message = "PointerCancel" }
system.dispatchMessage { target = screen, message = "LeftButtonDragged", x = 210, y = 20 }
assert(slider.Value == 4, "a second finger cancels the slider without another value update")
screen:clear()
print("PASS: range normalization, slider input/messages, and progress display")
