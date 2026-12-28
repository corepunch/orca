local core = require "orca.core"
require "orca.renderer"
require "orca.UIKit"
local filesystem = require "orca.filesystem"
local system = require "orca.system"

local root = assert(filesystem.loadObjectFromXmlString([[
<Screen Width="400" Height="260" ResizeMode="NoResize">
  <TextBlock Name="FailurePath" Text="" />
  <TextBlock Name="FailurePrefab" Text="" />
  <ActivityHost Name="Host" ActiveActivity="Home">
    <Activity Name="Home" InitiallyActive="true">
      <TextBlock Name="HomeContent" Text="Home" />
    </Activity>
    <Activity Name="AsyncGood" Prefab="tests/fixtures/navigation/Game.xml" LoadAsync="true" />
    <Activity Name="Broken" Prefab="tests/fixtures/navigation/missing-activity.xml" LoadAsync="true" />
    <Activity Name="Superseded" Prefab="tests/fixtures/navigation/Game.xml" LoadAsync="true" />
    <Activity Name="Deactivated" Prefab="tests/fixtures/navigation/Game.xml" LoadAsync="true" />
    <Activity Name="Detached" Prefab="tests/fixtures/navigation/Game.xml" LoadAsync="true" />
    <Node.Triggers>
      <MessageTrigger Message="ActivityHost.ActivityPrefabLoadFailed" Argument="ActivityPath" Equals="Broken">
        <Setter Target="../FailurePath" Property="Text" Value="Broken" />
      </MessageTrigger>
      <MessageTrigger Message="ActivityHost.ActivityPrefabLoadFailed" Argument="Prefab" Equals="tests/fixtures/navigation/missing-activity.xml">
        <Setter Target="../FailurePrefab" Property="Text" Value="missing-activity.xml" />
      </MessageTrigger>
    </Node.Triggers>
  </ActivityHost>
</Screen>]]))

local host = assert(root:findChild("Host", true))
local home = assert(root:findChild("Home", true))
local good = assert(root:findChild("AsyncGood", true))
local broken = assert(root:findChild("Broken", true))
local superseded = assert(root:findChild("Superseded", true))
local deactivated = assert(root:findChild("Deactivated", true))
local detached = assert(root:findChild("Detached", true))

local function pump_until(predicate, timeout_ms)
  local deadline = system.getTime() + timeout_ms
  repeat
    local event = system.peekMessage()
    if event and not event:is("Window.Paint") then
      system.dispatchMessage(root, event)
    elseif not event then
      system.sleep(2)
    end
    core.flushQueue()
  until predicate() or system.getTime() >= deadline
  return predicate()
end

assert(host.ActiveActivity == "Home" and home.Visible, "initial Activity remains active")
host:send("ActivityHost.ActivateActivity", { ActivationPath = "AsyncGood" })
assert(host.ActiveActivity == "Home" and home.Visible and good.IsLoading,
       "async activation keeps the current Activity visible while loading")
assert(pump_until(function()
  return host.ActiveActivity == "AsyncGood" and not good.IsLoading and
         root:findChild("GamePage", true) ~= nil
end, 2000), "successful async prefab load installs and activates the requested Activity")

host:send("ActivityHost.ActivateActivity", { ActivationPath = "Broken" })
assert(host.ActiveActivity == "AsyncGood" and broken.IsLoading,
       "a failing request leaves the current Activity active while loading")
assert(pump_until(function()
  return not broken.IsLoading and root:findChild("FailurePath", true).Text == "Broken"
end, 2000), "failed async load reports its Activity path")
assert(host.ActiveActivity == "AsyncGood" and root:findChild("FailurePrefab", true).Text == "missing-activity.xml",
       "failed async load reports the prefab and leaves the current Activity in place")

host:send("ActivityHost.ActivateActivity", { ActivationPath = "Superseded" })
assert(superseded.IsLoading, "superseded request begins loading")
host:send("ActivityHost.ActivateActivity", { ActivationPath = "Home" })
assert(host.ActiveActivity == "Home", "a later activation supersedes a pending request")
assert(pump_until(function() return not superseded.IsLoading end, 2000),
       "superseded request settles")
assert(host.ActiveActivity == "Home" and not root:findChild("GamePage", true),
       "superseded completion does not install stale prefab content")

host:send("ActivityHost.ActivateActivity", { ActivationPath = "Deactivated" })
assert(deactivated.IsLoading, "deactivated request begins loading")
host:send("ActivityHost.DeactivateActivity", { ActivationPath = "Deactivated" })
assert(pump_until(function() return not deactivated.IsLoading end, 2000),
       "deactivated request settles")
assert(host.ActiveActivity == "Home" and not root:findChild("GamePage", true),
       "deactivation prevents a stale async install")

host:send("ActivityHost.ActivateActivity", { ActivationPath = "Detached" })
assert(detached.IsLoading, "detached Activity request begins loading")
detached:removeFromParent()
assert(pump_until(function() return not detached.IsLoading end, 2000),
       "detached request settles")
assert(host.ActiveActivity == "Home" and not root:findChild("GamePage", true),
       "removing an Activity prevents a stale async install")

local parallel = assert(filesystem.loadObjectFromXmlString([[
<ActivityHost Parallel="true">
  <Activity Name="First" InitiallyActive="true"/>
  <Activity Name="A" LoadAsync="true" Prefab="tests/fixtures/navigation/Game.xml"/>
  <Activity Name="B" LoadAsync="true" Prefab="tests/fixtures/navigation/Game"/>
  <Node.Triggers>
    <DataTrigger Condition="false"><ApplyActivationAction Path="A"/></DataTrigger>
  </Node.Triggers>
</ActivityHost>]]))
root:addChild(parallel)
local a, b = parallel:findChild("A"), parallel:findChild("B")
local trigger = parallel.Triggers[1]
trigger.Condition = true
assert(a.IsLoading)
trigger.Condition = false
assert(not a.IsLoading and not a.Visible, "reverting before completion cancels the request")
parallel:send("ActivityHost.ActivateActivity", {ActivationPath="A"})
parallel:send("ActivityHost.ActivateActivity", {ActivationPath="B"})
assert(a.IsLoading and b.IsLoading)
assert(pump_until(function() return not a.IsLoading and not b.IsLoading end, 2000))
assert(a.Visible and b.Visible and a:findChild("GamePage") and b:findChild("GamePage"),
       "parallel requests can complete independently")
parallel:send("ActivityHost.ActivateActivity", {ActivationPath="A", ResetHistory=true})
parallel:removeFromParent()
assert(not a.IsLoading, "detaching the Activity host cancels pending reloads")

root:clear()
core.flushQueue()
print("PASS: asynchronous Activity prefab success, failure, supersession, and detach")
