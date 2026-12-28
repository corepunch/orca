local test = require "orca.test"
-- Tests for user interaction: Button click events, keyboard input into text
-- fields, Checkbox checked state, and Form.populateInputs().
-- Part of the full `test` target.

local orca = require "orca"
local core = require "orca.core"
local renderer = require "orca.renderer"
local ui = require "orca.UIKit"
local screen = ui.Screen { Width = 1000, Height = 1000, ResizeMode = "NoResize" }

-- ---------------------------------------------------------------------------
-- Button: LeftButtonDown event handler fires and button receives focus
-- ---------------------------------------------------------------------------
local function test_button_interaction()
	local clicked = false
	local button = screen + ui.Button { Width = 100, Height = 100,
		LeftButtonDown = function () clicked = true end }
	screen:UpdateLayout(screen.Width, screen.Height)
	-- Simulate a left mouse down event on the button
	orca.system.dispatchMessage {
		target = screen,
		message = "LeftButtonDown",
		x = 50,
		y = 25,
	}
	-- Verify that the button's LeftButtonDown handler was triggered and that the button is focused
	test.expect(clicked, "Button LeftButtonDown handler should be triggered by the event")
	test.expect(button:isFocused(), "Button should be focused after receiving a mouse down event")
	button:removeFromParent()
end

local function test_input_edit_messages()
	local started, changed, finished = false, nil, false
	local cursor
	local pointer = {}
	local input = screen + ui.Input {
		Width = 200, Height = 40,
		EditingStarted = function () started = true end,
		TextChanged = function (self, args) changed = args.Text end,
		CursorMoved = function (self, args) cursor = args.Cursor end,
		EditingFinished = function () finished = true end,
		PointerEntered = function () pointer[#pointer + 1] = "enter" end,
		PointerLeft = function () pointer[#pointer + 1] = "leave" end,
		ClickStarted = function () pointer[#pointer + 1] = "down" end,
		ClickCanceled = function () pointer[#pointer + 1] = "cancel" end,
	}
	screen:UpdateLayout(screen.Width, screen.Height)
	orca.system.dispatchMessage { target = screen, message = "MouseMoved", x = 20, y = 20 }
	orca.system.dispatchMessage { target = screen, message = "LeftButtonDown", x = 20, y = 20 }
	orca.system.dispatchMessage { target = screen, message = "MouseMoved", x = 300, y = 300 }
	core.flushQueue()
	test.expect_eq(table.concat(pointer, ","), "enter,down,leave,cancel",
		"Input press leaving its bounds should cancel and report pointer transitions")
	input:setFocus()
	orca.system.dispatchMessage { target = screen, message = "Char", text = "x" }
	core.flushQueue()
	test.expect(started, "Input.EditingStarted should fire when input receives focus")
	test.expect_eq(changed, "x", "Input.TextChanged should include the new user text")
	test.expect_eq(cursor, 1, "Input.CursorMoved should report the updated text cursor")
	local other = screen + ui.Input { Width = 200, Height = 40 }
	other:setFocus()
	core.flushQueue()
	test.expect(finished, "Input.EditingFinished should fire when input loses focus")
	input:removeFromParent()
	other:removeFromParent()
end

local function test_button_pointer_phases()
	local events = {}
	local button = screen + ui.Button {
		Width = 100, Height = 50,
		Enter = function () events[#events + 1] = "enter" end,
		Leave = function () events[#events + 1] = "leave" end,
		Down = function () events[#events + 1] = "down" end,
		Cancel = function () events[#events + 1] = "cancel" end,
		Click = function () events[#events + 1] = "click" end,
	}
	screen:UpdateLayout(screen.Width, screen.Height)
	orca.system.dispatchMessage { target = screen, message = "MouseMoved", x = 20, y = 20 }
	core.flushQueue()
	test.expect_eq(#events, 0, "Button.Enter is press-scoped, not a passive hover event")
	orca.system.dispatchMessage { target = screen, message = "LeftButtonDown", x = 20, y = 20 }
	orca.system.dispatchMessage { target = screen, message = "MouseMoved", x = 300, y = 300 }
	orca.system.dispatchMessage { target = screen, message = "LeftButtonUp", x = 300, y = 300 }
	core.flushQueue()
	test.expect_eq(table.concat(events, ","), "enter,down,leave,cancel",
		"Leaving during a press should cancel it and must not click")
	button:removeFromParent()
end

local function test_button_long_press()
	local long_press, canceled, clicked = false, false, false
	local button = screen + ui.Button {
		Width = 100, Height = 50, HoldInterval = 5,
		LongPress = function () long_press = true end,
		Cancel = function () canceled = true end,
		Click = function () clicked = true end,
	}
	screen:UpdateLayout(screen.Width, screen.Height)
	orca.system.dispatchMessage { target = screen, message = "LeftButtonDown", x = 20, y = 20 }
	local deadline = orca.system.getTime() + 1000
	while not long_press and orca.system.getTime() < deadline do
		local event = orca.system.getMessage()
		if event then orca.system.dispatchMessage(screen, event) end
	end
	core.flushQueue()
	test.expect(long_press, "Button.LongPress should fire while the pointer remains down")
	test.expect(canceled, "Button.Cancel should accompany a long press")
	orca.system.dispatchMessage { target = screen, message = "LeftButtonUp", x = 20, y = 20 }
	core.flushQueue()
	test.expect(not clicked, "A long press should not also click on release")
	button:removeFromParent()
end

-- ---------------------------------------------------------------------------
-- Input: native Char events accumulate translated text
-- ---------------------------------------------------------------------------
local function test_input_interaction()
	local config = { text = "Hello World!" }
	local input = screen + ui.Input { Width = 100, Height = 100 }
	input:setFocus()
	screen:UpdateLayout(screen.Width, screen.Height)
	-- Simulate key events: a real OS fires Char for each printable keypress
	for i = 1, #config.text do
		local ch = string.byte(config.text:sub(i, i))
		orca.system.dispatchMessage {
			target = screen,
			message = "Char",
			key = ch,
			text = config.text:sub(i, i),
		}
	end
	-- Verify that the input's Text property has been updated to match the simulated key presses
	test.expect_eq(input.Text, config.text, "Input text should match the simulated key presses")
	input:removeFromParent()
end

local function test_input_unicode(input_type)
	local input = screen + ui.Input { Type = input_type, Width = 200, Height = 40 }
	input:setFocus()
	for _, text in ipairs { "П", "р", "и", "в", "е", "т", "🙂" } do
		orca.system.dispatchMessage { target = screen, message = "Char", text = text }
	end
	test.expect_eq(input.Text, "Привет🙂", "Input should accept UTF-8 from the native keyboard")
	orca.system.dispatchMessage { target = screen, message = "KeyDown", key = 127 }
	test.expect_eq(input.Text, "Привет", "Backspace should remove one complete UTF-8 character")
	orca.system.dispatchMessage { target = screen, message = "KeyDown", key = 130 }
	orca.system.dispatchMessage { target = screen, message = "Char", text = "!" }
	test.expect_eq(input.Text, "Приве!т", "Left arrow should move across a complete UTF-8 character")
	input:removeFromParent()
end

local function test_input_native_event_routing()
	pump_messages(screen)
	local input = screen + ui.Input { Width = 200, Height = 40 }
	input:setFocus()
	local event = orca.system.Event { target = screen, message = "KeyDown", key = 97, modflags = 0, text = "" }
	-- Native keyboards post Char events without an object target.
	orca.system.dispatchMessage(nil, event)
	orca.system.translateMessage(event)
	pump_messages(screen)
	test.expect_eq(input.Text, "a", "The application screen should route untargeted native text to the focused input")
	input:removeFromParent()
end

local function test_input_preserves_platform_translation()
	pump_messages(screen)
	local input = screen + ui.Input { Width = 300, Height = 40 }
	input:setFocus()
	local cases = {
		{ key = 91, text = "{", modifiers = 1 },
		{ key = 93, text = "}", modifiers = 1 },
		{ key = 105, text = "I", modifiers = 1 },
		{ key = 32, text = " ", modifiers = 0 },
		{ key = 101, text = "é", modifiers = 0 },
	}
	for _, stroke in ipairs(cases) do
		local event = orca.system.Event { target = screen, message = "KeyDown",
			key = stroke.key, text = stroke.text, modflags = stroke.modifiers }
		orca.system.dispatchMessage(nil, event)
		orca.system.translateMessage(event)
		pump_messages(screen)
	end
	test.expect_eq(input.Text, "{}I é", "Translation preserves native braces, case, spaces and UTF-8")
	for _, modifier in ipairs { 2, 8 } do
		local event = orca.system.Event { target = screen, message = "KeyDown",
			key = 115, text = "s", modflags = modifier }
		orca.system.dispatchMessage(nil, event)
		orca.system.translateMessage(event)
		pump_messages(screen)
	end
	test.expect_eq(input.Text, "{}I é", "Control and Command shortcuts do not insert text")
	input:removeFromParent()
end

local function test_input_native_text_with_ancestor_shortcuts()
	local keys = 0
	local root = ui.Screen { Width = 320, Height = 120, ResizeMode = "NoResize" }
	local shortcuts = root + ui.Grid { KeyDown = function() keys = keys + 1; return false end }
	local input = shortcuts + ui.Input { Width = 300, Height = 40 }
	input:setFocus()
	for _, stroke in ipairs {
		{ key = 105, text = "i", translated = "I", modifiers = 1 },
		{ key = 32, text = "space", translated = " ", modifiers = 0 },
		{ key = 91, text = "[", translated = "{", modifiers = 1 },
	} do
		local before = input.Text or ""
		orca.system.dispatchMessage { target = root, message = "KeyDown",
			key = stroke.key, text = stroke.text, modflags = stroke.modifiers }
		pump_messages(root)
		test.expect_eq(input.Text or "", before,
			"An ancestor shortcut callback must not turn physical KeyDown names into input")
		orca.system.dispatchMessage { target = root, message = "Char",
			text = stroke.translated, modflags = stroke.modifiers }
		pump_messages(root)
	end
	test.expect_eq(keys, 3, "Printable keys still reach the ancestor shortcut callback")
	test.expect_eq(input.Text, "I {", "Native text preserves shifted case, spaces and punctuation exactly once")
	input:removeFromParent()
end

-- A phone has no arrow keys: a tap or drag moves the caret under the finger.
local function test_input_tap_places_caret()
	pump_messages(screen)
	-- Offset like a real form field: pointer messages carry screen coordinates.
	local form = screen + ui.StackView { Padding = 50 }
	local input = form + ui.Input { Width = 300, Height = 40, Text = "me@gmailc.com" }
	screen:UpdateLayout(screen.Width, screen.Height)
	local function point(message, x)
		orca.system.dispatchMessage { target = screen, message = message, x = 50 + x, y = 70 }
		pump_messages(screen)
	end
	local function typed(text)
		orca.system.dispatchMessage { target = screen, message = "Char", text = text }
		pump_messages(screen)
		screen:UpdateLayout(screen.Width, screen.Height)
	end
	point("LeftButtonDown", 1); point("LeftButtonUp", 1)
	test.expect(input:isFocused(), "A tap focuses the input")
	typed("[")
	test.expect_eq(input.Text, "[me@gmailc.com", "A tap at the left edge puts the caret before the text")
	point("LeftButtonDown", 299); point("LeftButtonUp", 299)
	typed("]")
	test.expect_eq(input.Text, "[me@gmailc.com]", "A tap past the text puts the caret at the end")
	local width = input.ActualWidth
	point("LeftButtonDown", 40); point("LeftButtonUp", 40)
	local before = input.Cursor
	test.expect(before > 0 and before < #input.Text, "A tap inside the text lands between its characters")
	point("LeftButtonDown", 40); point("LeftButtonDragged", 1); point("LeftButtonUp", 1)
	test.expect_eq(input.Cursor, 0, "Dragging a focused input slides the caret with the finger")
	test.expect(width > 0, "Layout measured the input")
	form:removeFromParent()
end

-- ---------------------------------------------------------------------------
-- Input (Checkbox): Checked property can be set and cleared
-- ---------------------------------------------------------------------------
local function test_input_checkbox()
	local checkbox = screen + ui.Input {
		Type = "Checkbox",
		Width = 24,
		Height = 24,
	}

	screen:UpdateLayout(screen.Width, screen.Height)

	-- The input type should be "Checkbox"
	test.expect_eq(checkbox.Type, "Checkbox", "Input type should be 'Checkbox'")

	-- Set and verify checked state
	checkbox.Checked = true
	test.expect(checkbox.Checked, "Checkbox should be checked after setting Checked = true")

	-- Unset and verify checked state
	checkbox.Checked = false
	test.expect(not checkbox.Checked, "Checkbox should be unchecked after setting Checked = false")

	checkbox:removeFromParent()
end

-- ---------------------------------------------------------------------------
-- Form: populateInputs collects all named child inputs into a table
-- ---------------------------------------------------------------------------
local function test_form_populate_inputs()
	local config = { username = "alice", password = "test_password_123" }
	local form = screen + ui.Form {
		Direction = "Vertical",
	}
	local username_input = form + ui.Input {
		Name = "username",
		Width = 200,
		Height = 30,
	}
	local password_input = form + ui.Input {
		Name = "password",
		Width = 200,
		Height = 30,
	}

	screen:UpdateLayout(screen.Width, screen.Height)

	-- Type text into the username input
	username_input:setFocus()
	for i = 1, #config.username do
		orca.system.dispatchMessage {
			target = screen,
			message = "Char",
			key = string.byte(config.username:sub(i, i)),
			text = config.username:sub(i, i),
		}
	end

	-- Type text into the password input
	password_input:setFocus()
	for i = 1, #config.password do
		orca.system.dispatchMessage {
			target = screen,
			message = "Char",
			key = string.byte(config.password:sub(i, i)),
			text = config.password:sub(i, i),
		}
	end

	-- Verify individual input texts
	test.expect_eq(username_input.Text, config.username, "Username input text should match typed keys")
	test.expect_eq(password_input.Text, config.password, "Password input text should match typed keys")

	-- Verify that populateInputs collects all named inputs as a table
	local data = form:populateInputs()
	test.expect_eq(type(data), "table", "populateInputs should return a table")
	test.expect_eq(data.username, config.username, "populateInputs should collect the username input value")
	test.expect_eq(data.password, config.password, "populateInputs should collect the password input value")

	form:removeFromParent()
end

-- ---------------------------------------------------------------------------
-- RadioGroup: click selects the correct option, fires SelectionChanged
-- ---------------------------------------------------------------------------
local function test_radio_group_interaction()
	local AX_KEY_SPACE = 32
	local AX_KEY_LEFTARROW = 130
	local selected_value = nil
	local old_value_seen = nil

	local group = screen + ui.RadioGroup {
		Width = 300,
		Height = 50,
		Direction = "Horizontal",
		StyleSheet = ui.loadObjectFromCssString [[
			.radio-option { opacity: 0.8; }
			.radio-option:checked { opacity: 1; }
			.radio-option:active { opacity: 0.5; }
		]],
		SelectionChanged = function (self, e)
			selected_value = self.SelectedValue
			if e then old_value_seen = e.OldValue end
		end,
	}
	local btn_c = group + ui.RadioButton { class = "radio-option", Value = "celsius",    Width = 100, Height = 30 }
	local btn_f = group + ui.RadioButton { class = "radio-option", Value = "fahrenheit", Width = 100, Height = 30 }

	screen:UpdateLayout(screen.Width, screen.Height)

	-- Click "fahrenheit" button using its computed screen position
	local fx = btn_f.ActualX + 5
	local fy = btn_f.ActualY + 5
	orca.system.dispatchMessage { target = screen, message = "LeftButtonDown", x = fx, y = fy }
	test.expect(btn_f.selected, "RadioButton exposes active state while pressed")
	test.expect_near(btn_f.Opacity, 0.5, 0.001, "Pressed radio uses :active styling independently of checked")
	orca.system.dispatchMessage { target = screen, message = "LeftButtonUp",   x = fx, y = fy }
	pump_messages(screen)

	test.expect_eq(group.SelectedValue, "fahrenheit", "RadioGroup.SelectedValue should be 'fahrenheit' after click")
	test.expect(btn_f.IsChecked,     "RadioButton fahrenheit should be IsChecked after click")
	test.expect(not btn_f.selected, "RadioButton clears pressed state after release")
	test.expect_near(btn_f.Opacity, 1, 0.001, "Checked radio uses :checked styling after release")
	test.expect(not btn_c.IsChecked, "RadioButton celsius should NOT be IsChecked after sibling click")
	test.expect_near(btn_c.Opacity, 0.8, 0.001, "Unchecked sibling uses base styling")
	test.expect_eq(selected_value, "fahrenheit", "SelectionChanged handler should receive the new SelectedValue")
	test.expect(old_value_seen == nil, "OldValue should be nil when nothing was previously selected")

	-- Click "celsius" — verify mutual exclusion and that OldValue is passed correctly
	local cx = btn_c.ActualX + 5
	local cy = btn_c.ActualY + 5
	orca.system.dispatchMessage { target = screen, message = "LeftButtonDown", x = cx, y = cy }
	orca.system.dispatchMessage { target = screen, message = "LeftButtonUp",   x = cx, y = cy }
	pump_messages(screen)

	test.expect_eq(group.SelectedValue, "celsius",    "RadioGroup.SelectedValue should switch to 'celsius'")
	test.expect(btn_c.IsChecked,     "RadioButton celsius should be IsChecked after click")
	test.expect(not btn_c.selected, "Checked radio is not kept in the pressed state")
	test.expect_near(btn_c.Opacity, 1, 0.001, "Newly checked radio matches :checked")
	test.expect(not btn_f.IsChecked, "RadioButton fahrenheit should NOT be IsChecked after sibling click")
	test.expect_near(btn_f.Opacity, 0.8, 0.001, "Deselected sibling clears :checked styling")
	test.expect_eq(selected_value, "celsius",     "SelectionChanged should report new SelectedValue")
	test.expect_eq(old_value_seen, "fahrenheit",  "SelectionChanged should report OldValue = 'fahrenheit'")

	-- Clicking the already-selected button should NOT fire SelectionChanged again
	selected_value = nil
	orca.system.dispatchMessage { target = screen, message = "LeftButtonDown", x = cx, y = cy }
	orca.system.dispatchMessage { target = screen, message = "LeftButtonUp",   x = cx, y = cy }
	pump_messages(screen)
	test.expect(selected_value == nil, "SelectionChanged should NOT fire when clicking already-selected button")

	-- Space selects the focused radio button.
	selected_value = nil
	old_value_seen = nil
	btn_f:setFocus()
	orca.system.dispatchMessage { target = screen, message = "KeyDown", key = AX_KEY_SPACE }
	pump_messages(screen)
	test.expect_eq(group.SelectedValue, "fahrenheit", "Space should select the focused radio button")
	test.expect(btn_f.IsChecked, "Focused RadioButton should be IsChecked after Space")
	test.expect_eq(selected_value, "fahrenheit", "Space selection should fire SelectionChanged")
	test.expect_eq(old_value_seen, "celsius", "Space selection should report OldValue")

	-- Arrow keys move selection and focus within the group.
	selected_value = nil
	old_value_seen = nil
	orca.system.dispatchMessage { target = screen, message = "KeyDown", key = AX_KEY_LEFTARROW }
	pump_messages(screen)
	test.expect_eq(group.SelectedValue, "celsius", "Left arrow should select the previous radio button")
	test.expect(btn_c.IsChecked, "Previous RadioButton should be IsChecked after Left arrow")
	test.expect(btn_c:isFocused(), "Previous RadioButton should receive focus after Left arrow")
	test.expect_eq(selected_value, "celsius", "Arrow selection should fire SelectionChanged")
	test.expect_eq(old_value_seen, "fahrenheit", "Arrow selection should report OldValue")

	group:removeFromParent()
end

-- RadioGroup: SelectedValue set at construction auto-checks the matching child
-- ---------------------------------------------------------------------------
local function test_radio_group_selected_value_sync()
	local group = screen + ui.RadioGroup {
		Width = 300, Height = 50,
		SelectedValue = "fahrenheit",
	}
	local btn_c = group + ui.RadioButton { Value = "celsius",    Width = 100, Height = 30 }
	local btn_f = group + ui.RadioButton { Value = "fahrenheit", Width = 100, Height = 30 }

	screen:UpdateLayout(screen.Width, screen.Height)

	test.expect(btn_f.IsChecked,     "RadioButton matching SelectedValue should be checked after Start")
	test.expect(not btn_c.IsChecked, "RadioButton not matching SelectedValue should be unchecked")

	group:removeFromParent()
end

-- RadioGroup: changing SelectedValue at runtime syncs child buttons
-- ---------------------------------------------------------------------------
local function test_radio_group_selected_value_runtime_change()
	local group = screen + ui.RadioGroup { Width = 300, Height = 50 }
	local btn_c = group + ui.RadioButton { Value = "celsius",    Width = 100, Height = 30 }
	local btn_f = group + ui.RadioButton { Value = "fahrenheit", Width = 100, Height = 30 }

	screen:UpdateLayout(screen.Width, screen.Height)

	group.SelectedValue = "celsius"
	test.expect(btn_c.IsChecked,     "Setting SelectedValue = 'celsius' should check celsius button")
	test.expect(not btn_f.IsChecked, "Setting SelectedValue = 'celsius' should uncheck fahrenheit button")

	group.SelectedValue = "fahrenheit"
	test.expect(btn_f.IsChecked,     "Setting SelectedValue = 'fahrenheit' should check fahrenheit button")
	test.expect(not btn_c.IsChecked, "Setting SelectedValue = 'fahrenheit' should uncheck celsius button")

	group:removeFromParent()
end

-- RadioButton: setting IsChecked = true programmatically syncs the group
-- ---------------------------------------------------------------------------
local function test_radio_button_programmatic_check()
	local selected_value = nil
	local group = screen + ui.RadioGroup {
		Width = 300, Height = 50,
		SelectionChanged = function(self) selected_value = self.SelectedValue end,
	}
	local btn_c = group + ui.RadioButton { Value = "celsius",    Width = 100, Height = 30 }
	local btn_f = group + ui.RadioButton { Value = "fahrenheit", Width = 100, Height = 30 }

	screen:UpdateLayout(screen.Width, screen.Height)

	btn_f.IsChecked = true
	pump_messages(screen)
	test.expect(btn_f.IsChecked,                  "Programmatic IsChecked = true should check button")
	test.expect(not btn_c.IsChecked,              "Programmatic check should uncheck sibling")
	test.expect_eq(group.SelectedValue, "fahrenheit", "Programmatic check should update group SelectedValue")
	test.expect_eq(selected_value, "fahrenheit",  "Programmatic check should fire SelectionChanged")

	group:removeFromParent()
end

orca.async = function (fn, ...) fn(...) end

-- Drain the platform message queue (needed after operations that post events
-- via axPostMessageDataW, e.g. SelectionChanged fired by RadioButton clicks).
function pump_messages(root)
	while true do
		local msg = orca.system.peekMessage()
		if not msg then return end
		orca.system.dispatchMessage(root, msg)
	end
end

test_button_interaction()
test_input_edit_messages()
test_button_pointer_phases()
test_button_long_press()
test_input_interaction()
test_input_unicode("Text")
test_input_unicode("Password")
test_input_native_event_routing()
test_input_preserves_platform_translation()
test_input_native_text_with_ancestor_shortcuts()
test_input_tap_places_caret()
test_input_checkbox()
test_form_populate_inputs()
test_radio_group_interaction()
test_radio_group_selected_value_sync()
test_radio_group_selected_value_runtime_change()
test_radio_button_programmatic_check()

print("All interaction tests passed.")
