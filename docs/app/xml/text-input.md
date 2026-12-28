# Text editing and composition

An `Input` enters the editing state when it gains focus. It sends
`Input.EnteredEditingState` and `Input.InputMethodAvailable`. On focus loss,
it sends `Input.InputMethodUnavailable` and `Input.LeftEditingState`.
`Input.EditingStarted` marks the first edit that changes the text, and
`Input.EditingFinished` closes a modified session on focus loss.

Send `Input.StartEditing` to focus the field. `Input.FinishEditing` commits
any marked text and releases focus. Pressing Enter during composition accepts
the preview. Otherwise Enter sends `Input.InputMethodAction` and either
inserts a newline in a multiline field or sends `Input.Submit` and ends editing.

## Selection

`Input.SelectText` takes an anchor `Start` and caret `End`. The read-only
`SelectionStart` and `SelectionEnd` report the ordered range, excluding the
end byte. All offsets are UTF-8 byte offsets, including `Cursor`. Use
`Input.SelectAll` or Control/Command+A to select the entire value. Shift
with an arrow key extends the selection. `Input.ClearSelection` collapses it
to the caret. Observe `Input.SelectionStarted`, `Input.SelectionChanged`
(with `Start` and `End`) and `Input.SelectionCleared`.

## Marked text

Native adapters on macOS, iOS and Android deliver composition to the focused
editor. A preview replaces the selection visually and leaves `Text` unchanged.
Password fields mask previews as well as committed text. Lua can exercise the
same editor messages directly.

```lua
local input = ui.Input {Text="a🙂b"}
input:send("Input.StartEditing")
input:send("Input.SelectText", {Start=1, End=5})
input:send("Input.UpdateCompositionText", {Text="にほんご", Cursor=-1})
assert(input.Text == "a🙂b" and input.CompositionText == "にほんご")
input:send("Input.CommitCompositionText", {Text="日本語"})
assert(input.Text == "a日本語b")
```

`Input.UpdateCompositionText` takes a `Cursor` relative to the preview.
Use -1 for its end. Each changed preview sends `Input.CompositionTextChanged`.
Omit `Text` from `Input.CommitCompositionText` to accept the current preview.
`Input.CompositionTextCommitted` carries the committed fragment, and
`Input.TextChanged` carries the resulting value when it changes.
An explicit commit without a preview inserts at the caret or replaces the
current selection. The caret normally follows the fragment. Set
`UseCursor="true"` and supply `Cursor` to position it inside the fragment
using a UTF-8 byte offset. Orca queues `CompositionTextCommitted` before
`TextChanged`. Both handlers see the resulting `Text` property.

`Input.CancelCompositionText`, Escape or an unexpected loss of focus discards
the preview and sends `Input.TextCompositionCanceled`. Canceling preserves the
original text and selection.

## Surrounding deletion

`Input.DeleteSurroundingText` accepts `Before` and `After` counts around the
caret. By default these count UTF-16 code units, as in Android's
`deleteSurroundingText`. Set `CodePoints` to true for Unicode code-point counts,
as in `deleteSurroundingTextInCodePoints`. Deletion expands partial ranges to
whole grapheme boundaries, so a request never leaves half of an emoji in the
UTF-8 text. An active selection is deleted as a unit.
