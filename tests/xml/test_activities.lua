local test = require "orca.test"
local orca = require "orca"
require "orca.UIKit"
local filesystem = require "orca.filesystem"
orca.async = function(fn, ...) fn(...) end

local root = filesystem.loadObjectFromXmlString([[
<Screen Width="400" Height="260" ResizeMode="NoResize">
  <TextBlock Name="PrefabAttached" Text="" />
  <TextBlock Name="PrefabDetached" Text="" />
  <TextBlock Name="ActivityActivated" Text="" />
  <TextBlock Name="ActivityDeactivated" Text="" />
  <TextBlock Name="ActivityNamePayload" Text="" />
  <TextBlock Name="DeactivatedActivityNamePayload" Text="" />
  <TextBlock Name="ActivityStatusPayload" Text="" />
  <TextBlock Name="PrefabActivityNamePayload" Text="" />
  <ActivityHost Name="Host" ActiveActivity="Home" LoopActivities="true">
    <Activity Name="Home" InitiallyActive="true">
      <TextBlock Name="HomeContent" Text="Home" />
    </Activity>
    <Activity Name="Details" Prefab="tests/fixtures/navigation/Game.xml">
      <Node.Triggers>
        <MessageTrigger Message="Activity.Activated">
          <Setter Target="../../ActivityActivated" Property="Text" Value="yes" />
        </MessageTrigger>
        <MessageTrigger Message="Activity.Activating" Argument="ActivityName" Equals="Details">
          <Setter Target="../../ActivityNamePayload" Property="Text" Value="Details" />
        </MessageTrigger>
        <MessageTrigger Message="Activity.StatusChanged" Argument="Status" Equals="Active">
          <Setter Target="../../ActivityStatusPayload" Property="Text" Value="Active" />
        </MessageTrigger>
        <MessageTrigger Message="Activity.Deactivated">
          <Setter Target="../../ActivityDeactivated" Property="Text" Value="yes" />
        </MessageTrigger>
        <MessageTrigger Message="Activity.Deactivated" Argument="ActivityName" Equals="Details">
          <Setter Target="../../DeactivatedActivityNamePayload" Property="Text" Value="Details" />
        </MessageTrigger>
      </Node.Triggers>
    </Activity>
    <Node.Triggers>
      <MessageTrigger Message="ActivityHost.ActivityPrefabAttached">
        <Setter Target="../PrefabAttached" Property="Text" Value="yes" />
      </MessageTrigger>
      <MessageTrigger Message="ActivityHost.ActivityPrefabAttached" Argument="ActivityName" Equals="Details">
        <Setter Target="../PrefabActivityNamePayload" Property="Text" Value="Details" />
      </MessageTrigger>
      <MessageTrigger Message="ActivityHost.ActivityPrefabDetached">
        <Setter Target="../PrefabDetached" Property="Text" Value="yes" />
      </MessageTrigger>
      <DataTrigger Condition="false">
        <ApplyActivationAction Path="Details" />
      </DataTrigger>
    </Node.Triggers>
  </ActivityHost>
</Screen>]])
assert(root, "Activity scene loads")
local host = root:findChild("Host", true)
local home = root:findChild("Home", true)
local details = root:findChild("Details", true)
assert(host and home and details, "ActivityHost and Activities are present")

assert(host.ActiveActivity == "Home" and home.Visible and not details.Visible,
    string.format("ActivityHost activation failed: ActiveActivity=%s Home.Visible=%s Details.Visible=%s",
        tostring(host.ActiveActivity), tostring(home.Visible), tostring(details.Visible)))

host:send("ActivityHost.ActivateActivity", { ActivationPath = "Details" })
assert(host.ActiveActivity == "Details" and details.Visible and not home.Visible,
    "ActivateActivity switches the exclusive host")
assert(root:findChild("GamePage", true), "Activity prefab is attached on activation")
assert(root:findChild("PrefabAttached", true).Text == "yes", "host sends ActivityPrefabAttached")
assert(root:findChild("ActivityActivated", true).Text == "yes", "Activity sends Activated")
assert(root:findChild("ActivityNamePayload", true).Text == "Details" and
       root:findChild("ActivityStatusPayload", true).Text == "Active" and
       root:findChild("PrefabActivityNamePayload", true).Text == "Details",
       "Activity and ActivityHost payloads expose ActivityName and Status")

host:send("ActivityHost.NavigateNext")
assert(host.ActiveActivity == "Home", "LoopActivities wraps forward navigation")
assert(not root:findChild("GamePage", true), "deactivation detaches prefab content by default")
assert(root:findChild("PrefabDetached", true).Text == "yes", "host sends ActivityPrefabDetached")
assert(root:findChild("ActivityDeactivated", true).Text == "yes", "Activity sends Deactivated")
assert(root:findChild("DeactivatedActivityNamePayload", true).Text == "Details",
       "deactivation payload includes ActivityName")

host:send("ActivityHost.NavigatePrevious")
assert(host.ActiveActivity == "Details" and root:findChild("GamePage", true),
    "previous navigation restores the other Activity and reloads its prefab")

host:send("ActivityHost.ActivateActivity", { ActivationPath = "Home" })
local trigger
for _, candidate in ipairs(host.Triggers) do
  if candidate.Condition ~= nil then trigger = candidate end
end
assert(trigger, "DataTrigger is present")
trigger.Condition = true
assert(host.ActiveActivity == "Details", "ApplyActivationAction applies its activation while true")
trigger.Condition = false
assert(host.ActiveActivity == "Home", "reverting an activation restores the prior Activity")

trigger.Condition = true
home:removeFromParent()
trigger.Condition = false
assert(host.ActiveActivity == "" and not details.Visible, "a removed Activity cannot be restored")
host:send("ActivityHost.NavigateNext")
assert(host.ActiveActivity == "Details")
details:removeFromParent()
assert(host.ActiveActivity == "", "removal clears the active child")
root:clear()
print("PASS: Activity lifecycle, exclusive navigation, prefab lifecycle, and reversible activation")
