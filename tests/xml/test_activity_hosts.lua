local test = require "orca.test"
local orca = require "orca"
require "orca.UIKit"
local filesystem = require "orca.filesystem"

local root = filesystem.loadObjectFromXmlString([[
<Screen Width="320" Height="200" ResizeMode="NoResize">
  <ActivityHost Name="ParallelHost" Parallel="true" ActiveActivity="First">
    <Activity Name="First" InitiallyActive="true" />
    <Activity Name="Second" InitiallyActive="true" />
    <Activity Name="Third" />
    <Activity Name="Container">
      <ActivityHost Name="InnerHost" ActiveActivity="One">
        <Activity Name="One" InitiallyActive="true" />
        <Activity Name="Two" />
      </ActivityHost>
    </Activity>
    <Node.Triggers>
      <DataTrigger Condition="false">
        <ApplyActivationAction Path="Container/InnerHost/Two" />
      </DataTrigger>
    </Node.Triggers>
  </ActivityHost>
</Screen>]])
assert(root, "parallel ActivityHost scene loads")
local host = root:findChild("ParallelHost", true)
local first = root:findChild("First", true)
local second = root:findChild("Second", true)
local third = root:findChild("Third", true)
local container = root:findChild("Container", true)
local inner = root:findChild("InnerHost", true)
local one = root:findChild("One", true)
local two = root:findChild("Two", true)
assert(host and first and second and third and container and inner and one and two,
    "nested hosts and activities are present")

assert(first.Visible and second.Visible and not third.Visible,
    "parallel host starts each InitiallyActive child")
host:send("ActivityHost.ActivateActivity", { ActivationPath = "Third" })
assert(first.Visible and second.Visible and third.Visible,
    "parallel activation preserves other active children")
host:send("ActivityHost.DeactivateActivity", { ActivationPath = "Second" })
assert(first.Visible and not second.Visible and third.Visible,
    "parallel deactivation affects only its named child")

host:send("ActivityHost.ActivateActivity", { ActivationPath = "Container/InnerHost/Two" })
assert(container.Visible and inner.ActiveActivity == "Two" and two.Visible,
    "nested activation path activates each containing Activity")
local trigger = host.Triggers[1]
trigger.Condition = true
assert(inner.ActiveActivity == "Two", "ApplyActivationAction resolves a nested Activity")
trigger.Condition = false
assert(inner.ActiveActivity == "Two", "reverting an already active nested Activity preserves it")

host:send("ActivityHost.ActivateActivity", { ActivationPath = "Container/InnerHost/One" })
trigger.Condition = true
assert(inner.ActiveActivity == "Two", "nested ApplyActivationAction changes the selected Activity")
trigger.Condition = false
assert(inner.ActiveActivity == "One", "nested ApplyActivationAction restores the prior Activity")

host:send("ActivityHost.DeactivateActivity", { ActivationPath = "Container" })
assert(not container.Visible)
trigger.Condition = true
assert(container.Visible and two.Visible, "a nested action opens its containing Activity")
trigger.Condition = false
assert(not container.Visible and inner.ActiveActivity == "One" and first.Visible and third.Visible,
       "revert restores the outer and inner hosts without deactivating unrelated Activities")
third:removeFromParent()
assert(host.ActiveActivity == "First" and first.Visible, "detach restores a remaining parallel child")

root:clear()
print("PASS: parallel ActivityHost activation, individual deactivation, nested paths, and reversible activation")
