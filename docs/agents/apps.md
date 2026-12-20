# Application authoring

For creating or reorganizing an app, start with
[`orca-app-authoring`](../../.opencode/skills/orca-app-authoring/SKILL.md).
The maintained conventions live in [Building ORCA applications](../app/index.md)
and [App styling](../app/styling.md). They distinguish supported behavior,
recommended defaults, and remaining engine gaps. Preserve an explicit user
choice or an established project architecture when doing local feature work.

For public-facing apps, follow the [default app languages](../app/index.md#default-app-languages).

### Scene format: XML only

Author application pages, templates and scenes in XML. All applications use
the same XML reader. Add tests that load application pages to `APP_LUA_TESTS`
in the Makefile.

## UI design skill

For designing or reviewing screens and components, use the [`orca-ui-design`](../../.opencode/skills/orca-ui-design/SKILL.md) skill (adapted from Apple HIG principles for ORCA's declarative modern UI).

For `apps/chat`, preserve its current Windows Phone / Metro direction. Read
[Chat design decisions and references](../../apps/chat/DESIGN.md) for the visual
baseline, historical sources, and footer/photo-message rules.
For Windows Phone screen reviews and authoring, use the
[Windows Phone UI cheatsheet](../windows-phone-ui-cheatsheet.md) for
versioned reference metrics, control choice, padding ownership, and
Pivot/Panorama guidance. Keep historical requirements, ORCA adaptations,
and explicit app decisions distinct.

## Icons

Use [Lucide Icons](https://lucide.dev/icons) for SVG icons. Import raw,
stroke-based SVG with `stroke="currentColor"`. `VectorView` automatically
renders an SVG as a template alpha mask tinted by `Foreground` / CSS `color`.
Verify supported properties for other image controls instead of assuming a
`-orca-tint-mode` CSS declaration exists.
