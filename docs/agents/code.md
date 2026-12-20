# Lua API naming

`.cgen` methods use PascalCase (`FindChild`, `AddChild`). Codegen lowercases the
first letter for Lua (`findChild`, `addChild`). The generated
`*_export.c` registration tables are authoritative for actual exported names.

## C coding style

Keep functions compact without hiding complex control flow:

```c
if (!ic->ItemsSource) return FALSE;                 // guard clause
return Con_Printf("error"), FALSE;                  // side effect + return
struct Object *o = tpl ? OBJ_Instantiate(tpl)       // initializer ternary
                       : OBJ_Create(ID_TextBlock);
n && (n->DataContext = OBJ_GetComponent(data, ID_DataObject));
FOR_EACH_OBJECT(c, hObject) { first = c; break; }
```

Use short-circuit assignment only for a simple pointer/truthiness guard and one
expression. Use a plain `if` for complex conditions, multiple statements, or
long calls. Comment intent only when the code does not make it obvious.
