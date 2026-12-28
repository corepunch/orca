local core = require "orca.core"
local ui = require "orca.UIKit"
local system = require "orca.system"
local fs = require "orca.filesystem"
local screen = ui.Screen { Width=360, Height=240, ResizeMode="NoResize" }
local initial = ui.Input {Cursor=5, Text="a🙂b"}
assert(initial.Cursor == 5 and initial.SelectionStart == 5 and initial.SelectionEnd == 5,
       "an authored caret can precede its initial text")
assert(fs.loadObjectFromXmlString('<Input Cursor="5" Text="a🙂b"/>').Cursor == 5)
local input = assert(fs.loadObjectFromXmlString([[
<Input Text="a🙂b" Width="220" Height="40">
  <Node.Triggers>
    <MessageTrigger Message="Input.CompositionTextCommitted" Argument="Text" Equals="日本語">
      <Setter Property="Opacity" Value="0.5"/>
    </MessageTrigger>
  </Node.Triggers>
</Input>]]))
screen:addChild(input)
local events, changes, commits = {}, {}, {}
for _, name in ipairs {
  "EnteredEditingState", "LeftEditingState", "InputMethodAvailable", "InputMethodUnavailable",
  "EditingStarted", "EditingFinished", "SelectionStarted", "SelectionCleared", "SelectionChanged",
  "TextCompositionCanceled", "InputMethodAction", "TextChanged"
} do
  input[name] = function() events[name] = (events[name] or 0) + 1 end
end
input.CompositionTextChanged = function(_, args) changes[#changes+1] = args.Text end
input.CompositionTextCommitted = function(_, args)
  commits[#commits+1] = {Text=args.Text, Value=input.Text}
end
input:send("Input.StartEditing")
core.flushQueue()
assert(input:isFocused() and events.EnteredEditingState == 1 and events.InputMethodAvailable == 1)
assert(not events.EditingStarted, "entering an editor is distinct from making its first edit")
input:send("Input.SelectText", {Start=1, End=5})
input:send("Input.UpdateCompositionText", {Text="に", Cursor=-1})
input:send("Input.UpdateCompositionText", {Text="日本語", Cursor=3})
screen:UpdateLayout(360, 240)
core.flushQueue()
assert(input.Text == "a🙂b" and input.CompositionText == "日本語" and not events.TextChanged)
assert(changes[1] == "に" and changes[2] == "日本語", "queued previews own their strings")
input:send("Input.CancelCompositionText")
core.flushQueue()
assert(input.Text == "a🙂b" and input.SelectionStart == 1 and input.SelectionEnd == 5)
assert(events.TextCompositionCanceled == 1 and not events.EditingStarted)
input:send("Input.UpdateCompositionText", {Text="にほんご", Cursor=-1})
input:send("Input.CommitCompositionText", {Text="日本語"})
core.flushQueue()
assert(input.Text == "a日本語b" and input.Cursor == 10 and input.Opacity == 0.5)
assert(#commits == 1 and commits[1].Text == "日本語" and commits[1].Value == "a日本語b")
assert(events.SelectionStarted == 1 and events.SelectionCleared == 1 and events.SelectionChanged == 2)
assert(events.EditingStarted == 1 and events.TextChanged == 1)
input:send("Input.SelectAll")
input:send("Input.UpdateCompositionText", {Text="中", Cursor=-1})
input:send("Input.CommitCompositionText")
assert(input.Text == "中" and input.Cursor == 3, "commit without a replacement accepts the preview")
core.flushQueue()
assert(#commits == 2 and commits[2].Text == "中")
system.dispatchMessage {target=screen, message="KeyDown", key=130, modflags=1}
assert(input.SelectionStart == 0 and input.SelectionEnd == 3)
system.dispatchMessage {target=screen, message="Char", text="é"}
assert(input.Text == "é" and input.Cursor == 2, "typing replaces a keyboard selection")
system.dispatchMessage {target=screen, message="KeyDown", key=13}
core.flushQueue()
assert(events.EditingStarted == 1 and events.EditingFinished == 1 and events.InputMethodAction == 1)
assert(events.InputMethodUnavailable == 1 and events.LeftEditingState == 1)
input:send("Input.StartEditing")
core.flushQueue()
input:send("Input.UpdateCompositionText", {Text="候補", Cursor=-1})
local other = screen + ui.Input {}
other:setFocus()
core.flushQueue()
assert(events.TextCompositionCanceled == 2 and input.Text == "é" and events.EditingFinished == 1)
input:send("Input.CommitCompositionText", {Text="done"})
core.flushQueue()
assert(input.Text == "édone" and #commits == 3 and commits[3].Text == "done" and commits[3].Value == "édone",
       "an explicit commit without a preview inserts at the current cursor and reports the final value")
input.Text = "a🙂bcd"
input.Cursor = 5
input:send("Input.DeleteSurroundingText", {Before=2, After=2})
core.flushQueue()
assert(input.Text == "ad" and input.Cursor == 1,
       "multi-unit surrounding deletion removes complete emoji and requested adjacent graphemes")
input.Text = "a🙂bcd"
input.Cursor = 5
input:send("Input.DeleteSurroundingText", {Before=1, After=2, CodePoints=true})
core.flushQueue()
assert(input.Text == "ad" and input.Cursor == 1,
       "code-point surrounding deletion handles Android's code-point InputConnection API")
screen:clear()
print("PASS: input method composition, selection and editing lifecycle")
