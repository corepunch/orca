# ORCA

Choose the relevant skill in `.opencode/skills/`. Edit only that canonical copy.
Use the [skill and task map](docs/agents/skills.md) if the owner is unclear.
Coordinate independent work and avoid duplicate reads.

## Source priority

Stop as soon as the task is clear:

1. The applicable `.opencode/skills/<name>/SKILL.md` for workflow.
2. Handwritten `docs/` for architecture, conventions, and system behavior.
3. `.opencode/generated/{c,lua,xml}/<module>/` for generated API reference.
4. `docs/generated/{c,lua,xml}/<module>/`, the developer-facing mirror.
5. The relevant `.cgen` when changing API shape or generated docs are absent.
6. `ctags`, then narrow `rg`, then implementation files.

The generated Markdown is API documentation produced from `.cgen`; it is not a
generated skill. Skills consume that neutral reference rather than owning
copies of it.

## Work by scope

- Start with the target and nearest helper. Use a focused search if needed.
  Ask only when missing information would change the result.
- Run applicable lint, type, build and test checks once per feature. For tests
  consult [testing](docs/TESTING.md) and the target. Read `tests/test_local.h`
  only for shared macros. For docs, check links and whitespace.
- Author app pages, scenes and templates in XML. Add page-loading tests to
  `APP_LUA_TESTS`. Preserve established app design and explicit user choices.

## On-demand guides

- [App authoring, languages, design skills, Chat styling and icons](docs/agents/apps.md)
- [API documentation generation and property traversal](docs/agents/codegen.md)
- [Lua names and C style](docs/agents/code.md)
- [Encarta articles](docs/agents/encarta.md)
- [Chat and Appwrite tests](docs/agents/chat.md). Live checks require an explicit request.
