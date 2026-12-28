local core = require "orca.core"
require "orca.UIKit"
local fs = require "orca.filesystem"

local root = assert(fs.loadObjectFromXmlString([[
<Node2D>
  <Node2D Name="Curve" Width="10" Components="PropertyTargetEasingInterpolator"
          InterpolatedProperty="Node.Width" InterpolationDuration="0" NotifyInterpolationCompleted="true">
    <Node.Triggers>
      <MessageTrigger Message="PropertyTargetEasingInterpolator.Completed" Argument="Property" Equals="Width">
        <Setter Property="Opacity" Value="0.5"/>
      </MessageTrigger>
    </Node.Triggers>
  </Node2D>
  <Node2D Name="Spring" Height="5" Components="PropertyTargetInterpolator"
          InterpolatedProperty="Height" Acceleration="0">
    <Node.Triggers>
      <MessageTrigger Message="PropertyTargetInterpolator.Completed" Argument="Property" Equals="Height">
        <Setter Property="Opacity" Value="0.25"/>
      </MessageTrigger>
    </Node.Triggers>
  </Node2D>
</Node2D>]]))
local curve = root:findChild("Curve", false)
local spring = root:findChild("Spring", false)
curve.Width = 20
curve.Width = 40
spring.Height = 15
assert(curve.Width == 10 and spring.Height == 5, "writes change targets until the animation step")
core.flushQueue()
assert(curve.Width == 40 and curve.Opacity == 0.5, "easing reports completion with the property name")
assert(spring.Height == 15 and spring.Opacity == 0.25, "spring completion identifies its property")
curve.Opacity = 1
curve.Width = 40
curve:send("Object.Animate")
assert(curve.Opacity == 1, "an unchanged target cannot complete twice")
curve.NotifyInterpolationCompleted = false
curve.Width = 70
core.flushQueue()
assert(curve.Width == 70 and curve.Opacity == 1, "notification can be disabled independently")
curve.Width = 80
curve:send("PropertyTargetEasingInterpolator.SetEnabled", { TargetName = "Other", Enabled = false })
assert(curve.Width == 70, "addressed commands ignore other interpolators")
curve:send("PropertyTargetEasingInterpolator.SetEnabled", { TargetName = "Curve", Enabled = false })
assert(curve.Width == 80, "disabling exposes an in-flight target")
curve.Width = 90
assert(curve.Width == 90, "disabled interpolation passes through writes")
curve:send("PropertyTargetEasingInterpolator.SetEnabled", { Enabled = true })
curve.Width = 100
assert(curve.Width == 90, "re-enabling interpolates new writes")
core.flushQueue()
assert(curve.Width == 100)
spring.Opacity = 1
spring.Height = 50
spring:removeFromParent()
core.flushQueue()
assert(spring.Opacity == 1 and spring.Height == 15, "detach cancels the pending destination")
root:clear()
print("PASS: named target interpolation completions, suppression and cancellation")
