# Agents and skills

Agents are classic implementation roles under `.opencode/agents/`; skills are
task playbooks under `.opencode/skills/`. The same skills are reachable as
`.claude/skills/` (Claude Code) and `.agents/skills/` (Codex); both are
symlinks, so edit only `.opencode/skills/`. Choose the task skill first, then
use an agent when delegation or specialist ownership is useful.

| Typical task | Skill | Agent |
|---|---|---|
| Create an app or choose its architecture, state, and navigation | `orca-app-authoring` | `lua-developer` or `xml-ui-developer` |
| Add a class, property, field, method, message, struct, or enum | `orca-api-codegen` | `engine-developer` |
| Implement a cross-cutting engine feature | `orca-feature-implementation` | `engine-developer` |
| Expose an existing or new API to Lua | `orca-lua-exposure` | `lua-developer` |
| Write Lua or MoonScript programs | `orca-lua-authoring` | `lua-developer` |
| Write UI/package XML | `orca-xml-authoring` | `xml-ui-developer` |
| Define images, textures, shaders, font families, or scenes | `orca-xml-assets-scenes` | `renderer-developer` |
| Build or debug a 3D app: SceneKit scene XML, shaders/materials, animation players bound to inputs, running it | `orca-3d-scene` | `renderer-developer` |
| Author a Blender scene for ORCA and export it (`tools/blender-export.py`, `orca-fbx`) | `orca-blender-pipeline` | `renderer-developer` |
| Bind Lua to XML with controllers, events, or data bindings | `orca-controller-binding` | `lua-developer` or `xml-ui-developer` |
| Add or update tests | `orca-testing` | `test-writer` |
| Apply C or CSS conventions | `orca-c-style` or `orca-css` | relevant implementation agent |

## Task read order

| Task | Read after its skill |
|---|---|
| Build / test | `docs/BUILD.md`, `docs/TESTING.md` |
| Architecture / application structure | `docs/PROJECT_MAP.md`, `docs/app/index.md` |
| Class / component | generated reference for its module, then related docs |
| Lua API | generated Lua reference, then `docs/LUA_API.md` |
| UI / layout / XML / style | `docs/UI_SYSTEM.md`, `docs/app/styling.md` |
| Text rendering / fonts / glyphs | `docs/renderer-internals.md` → *Text Rendering Pipeline* |
| 3D scene / Blender export | `docs/animations.md`, `docs/renderer-internals.md` → *UI Materials* for shader-owned uniforms |
| C style | `docs/CODING_STYLE.md` |
