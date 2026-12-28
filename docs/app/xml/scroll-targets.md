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

Set `Node2D.SnapPoints` to comma-separated vertical content offsets. With
`OverflowY="Scroll"`, the node settles at the nearest point within its
scroll bounds after touch release or wheel input. For example, `SnapPoints="0,-240,-480"` creates
three vertical stops. Empty `SnapPoints` leaves the existing free scrolling
behavior in place. The node posts `Node2D.SnapRequest` when it begins settling,
with the current `Offset` and proposed `Target`. A trigger can change
the writable property
`SnapTarget` to choose another destination before settling completes.

## TrajectoryListBox

`TrajectoryListBox` uses the ordinary retained `ItemsSource` and `ItemTemplate`
properties. It positions generated rows along a vertical circular arc
with tangent extensions. Set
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

## TrajectoryList3D

In SceneKit, set `Viewport3D.TrajectoryTarget` to the path of a
`TrajectoryList3D` to route drags and arrow keys to the list. Child nodes
are spaced by distance along the path through the supplied points. Omitting
the path lays out the items horizontally.

```xml
<Viewport3D Width="300" Height="180" TrajectoryTarget="Scene/Path">
  <Scene Name="Scene">
    <TrajectoryList3D Name="Path" DragDistance="100" Spacing="4">
      <TrajectoryList3D.Trajectory>
        <Trajectory>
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
