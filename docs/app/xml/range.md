# Range controls

`Range` stores a bounded numeric value. `Slider` lets the user change that
value with pointer, touch, or keyboard input. `ProgressBar` displays a range
without accepting input.

```xml
<Slider MinimumValue="0" MaximumValue="100" StepValue="5" Value="30"
        Orientation="Horizontal" />
<ProgressBar Progress="0.3"
             Orientation="Horizontal" />
```

`Value` is clamped to `MinimumValue` and `MaximumValue`. If `StepValue` is
positive, the value snaps to the nearest step measured from the minimum. A
zero step permits continuous values. `NormalizedValue` is read-only and reports
the position from zero to one. An empty or reversed range normalizes to zero.
The range's `TrackColor`, `FillColor`, `ThumbColor`, and `ThumbSize` properties
control its appearance.

Slider arrows adjust by `StepValue`. With no positive step, each arrow adjusts
by one percent of the range. `Home` and `End` select the minimum and maximum.
Pointer and touch presses start a value-change interaction, dragging updates the
value, and release ends the interaction. The slider retains pointer input while
dragging outside its bounds.

`Range.ValueChangeStarted` and `Range.ValueChangeFinished` mark interactive
changes. `Range.ValueChanged` fires for both user and programmatic value
changes, with `OldValue` and `Value` message arguments. The trigger below dims the slider on a value change.

```xml
<Slider MinimumValue="0" MaximumValue="10" StepValue="1">
  <Node.Triggers>
    <MessageTrigger Message="Range.ValueChanged">
      <Setter Property="Opacity" Value="0.8"/>
    </MessageTrigger>
  </Node.Triggers>
</Slider>
```

`Value` is a normal property and supports the usual one-way and two-way
bindings. A `ProgressBar` exposes `Progress`, a fraction clamped to `[0, 1]`,
and can bind directly to a normalized progress value.
