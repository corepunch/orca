# Generated API documentation

`.cgen` is the authoritative source for public API shape. This includes
classes, inheritance, properties, fields, methods, messages, structs, enums,
interfaces, functions, and Lua export metadata. Every API-shape change must be
made in the relevant `.cgen`, including exposing an existing implementation to
Lua.

```bash
# Generate C code and canonical C/Lua/XML API docs
make modules

# Generate canonical docs and copy them to docs/generated
make -f tools/Makefile MODULE_ROOT= documentation
```

Canonical output is
`.opencode/generated/{c,lua,xml}/<module>/`; `documentation` mirrors it to
`docs/generated/{c,lua,xml}/<module>/`. Both trees are ignored build outputs.
On a fresh checkout, generate them before API lookup. If generation is
unavailable, read only the relevant `.cgen` as the fallback.

Never edit `generated/`, `.opencode/generated/`, or `docs/generated/` by hand.
After `.cgen` changes, run `make modules`.

## `walk_prop` invariants

`walk_prop` in `tools/codegen/plugins/properties.c` recursively emits property
definitions for classes and structs:

- It ucfirsts and dot-joins path segments, then `axis_transform` converts the
  path to the public leaf name.
- It always emits the FNV-1a32 `ID_{CLASS}_{LEAF}` for
  `{class_name}.{leaf}`.
- With `record_enum=1`, a non-struct or sealed leaf also emits its `offsetof`
  macro, records the accessor case, and increments `pidx`.
- Non-sealed structs recurse through fields; fixed arrays recurse once per
  indexed element.
- `MAX_DEPTH` is 16. Class emission has `record_enum=1` and a valid `pidx`;
  struct emission has `record_enum=0` and `pidx=NULL`.
- Sealed structs are leaves. `emit_class` owns and frees every name/address
  allocated in `cases`, including error paths.
