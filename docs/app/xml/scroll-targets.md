# Scrolling, zoom and trajectory lists

## Pinch and zoom

Set `ZoomEnabled="true"` on a `Node2D` viewport to scale and pan its
contents around the gesture center. The same transform controls drawing and
hit testing. `Zoom` starts at 1 and is bounded by `MinZoom` and `MaxZoom`
(defaults 1 and 4). Send `Node2D.ZoomTo` with `Zoom`, `X` and `Y` to set the
scale around a point in viewport coordinates. `Node2D.ScrollZoomed` carries
the resulting `Zoom`.

```xml
<Node2D Width="320" Height="200" ZoomEnabled="true" MinZoom="0.5" MaxZoom="3"
        Components="PinchManipulator" RotationEnabled="true">
  <TextBlock Text="Pinch to zoom"/>
</Node2D>
```

Attach `PinchManipulator` to receive `PinchStarted`, `PinchMoved`,
`PinchFinished` and `PinchCanceled`, even when automatic zoom is disabled.
`X` and `Y` give the center in screen coordinates. `Scale` and `Rotation`
accumulate from the start of the gesture, with clockwise angles in radians.
`RotationEnabled` opts a zoomable viewport into rotation. Its
`ContentRotation` property uses degrees.

For headless tests, use `system.dispatchMessage` with `target=screen`,
`message="Gesture"` and a `phase` of `"begin"`, `"update"`, `"end"` or
`"cancel"`. Supply `x`, `y`, optional `previousX` and `previousY`, and the
incremental `scale` and `rotation` of the update.

## Snap points

Set `Node2D.SnapPoints` to comma-separated vertical content offsets and
`SnapPointsX` to horizontal offsets. With `OverflowY="Scroll"`, the node
settles vertically at the nearest point after touch release or wheel input.
`OverflowX="Scroll"` enables horizontal snapping. For example,
`SnapPoints="0,-240,-480"` creates three vertical stops and
`SnapPointsX="0,-320,-640"` creates three horizontal stops. Set both lists to
snap on both axes in the same gesture. An empty list leaves that axis free to
scroll. Values are clamped to the content bounds.

When settling begins, `Node2D.SnapRequest` carries `Offset` and `Target` for
the vertical axis and `OffsetX` and `TargetX` for the horizontal axis. A
trigger can set `SnapTarget` or `SnapTargetX` to change the destination before
settling completes. For example, a horizontal-only snap can use
`SnapPointsX="0,-320,-640"` and inspect or replace `SnapTargetX` in its
`SnapRequest` trigger.

## TrajectoryListBox

`TrajectoryListBox` uses the ordinary retained `ItemsSource` and `ItemTemplate`
properties. It positions generated rows along a vertical circular arc
with tangent extensions by default. Set
`TrajectoryRadius` to control the curve and `ItemSpacing` to control the arc
distance between rows. `CursorOffset` locates the cursor as a fraction of the
viewport height. `TargetIndex` identifies the row nearest that cursor, and the
control posts `TrajectoryListBox.TargetChanged` when that row changes. It also
posts `ItemVisible` and `ItemHidden` as retained rows are created or released,
and `ItemSelected` when a user taps a row. The selected data object is exposed
through the inherited `ItemsControl.SelectedItem` property.

Set `OverflowY="Scroll"` for interactive scrolling or change
`Node2D.ContentOffset` directly. The default radius is 180 points, spacing
is 64 points and the cursor is halfway down the viewport. The zero-based
`TargetIndex` is -1 for an empty list. `TargetChanged` carries `Index` and
`Item`.

Set `Path` to authored `x y` coordinate pairs separated by semicolons to place
rows along a 2D polyline instead of the default arc. Coordinates are in
viewport-local layout points. The path midpoint is the cursor. Rows
are spaced by `ItemSpacing`, and the first and last segment tangents extend
past the endpoints. Set `SmoothPath="true"` to fit a Catmull-Rom curve through
those points while retaining arc length spacing. For example,
`Path="40 60; 100 80; 170 40"`.

## TrajectoryList3D

In SceneKit, set `Viewport3D.TrajectoryTarget` to the path of a
`TrajectoryList3D` to route drags and arrow keys to the list. Child nodes
are spaced by distance along the path through the supplied points. The default
`Trajectory.Interpolation="Linear"` preserves straight segments.
`CatmullRom` fits a smooth curve through the control points and spacing follows
its approximated arc length. Omitting the path lays out the items horizontally.

```xml
<Viewport3D Width="300" Height="180" TrajectoryTarget="Scene/Path">
  <Scene Name="Scene">
    <TrajectoryList3D Name="Path" DragDistance="100" Spacing="4">
      <TrajectoryList3D.Trajectory>
        <Trajectory Interpolation="CatmullRom">
          <TrajectoryPoint Position="-4 0 0"/>
          <TrajectoryPoint Position="0 0 0"/>
          <TrajectoryPoint Position="0 0 4"/>
        </Trajectory>
      </TrajectoryList3D.Trajectory>
      <Node3D Name="A"/>
      <Node3D Name="B"/>
      <Node3D Name="C"/>
    </TrajectoryList3D>
  </Scene>
</Viewport3D>
```

`ScrollAxis` defaults to the horizontal axis. `DragDistance` defaults to 80
viewport points per item. Dragging changes `SelectedItemIndex` continuously.
Release or send `TrajectoryList3D.ScrollToItem` with a zero-based `Index` to
choose a destination. The read-only `TargetIndex` records it and
`TrajectoryList3D.TargetChanged` carries `Index` and `Item` when it changes.
Set `Looping="true"` to wrap at either end.
