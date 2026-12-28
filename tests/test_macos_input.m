#import <AppKit/AppKit.h>
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
#include <include/orca.h>
#include <include/api.h>
#include <core/core.h>
#include <UIKit/UIKit.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int luaopen_orca(lua_State *L);
extern int luaopen_orca_core(lua_State *L);
extern int luaopen_orca_UIKit(lua_State *L);

@interface NSObject (OrcaTextClientPrivate)
- (void)setTarget:(struct Object *)target;
- (NSString *)string;
@end

static void check_range(id<NSTextInputClient> client, NSRange expected, char const *message)
{
  NSRange range = client.selectedRange;
  if (!NSEqualRanges(range, expected)) {
    fprintf(stderr, "FAIL: %s: expected {%lu,%lu}, got {%lu,%lu}\n", message,
      (unsigned long)expected.location, (unsigned long)expected.length,
      (unsigned long)range.location, (unsigned long)range.length);
    abort();
  }
}

int main(void)
{
  @autoreleasepool {
    lua_State *L = luaL_newstate();
    assert(L);
    luaL_openlibs(L);
    assert(luaL_dostring(L, "package.path = 'share/?.lua;share/?/init.lua;' .. package.path") == LUA_OK);
    luaL_requiref(L, "orca", luaopen_orca, 1); lua_pop(L, 1);
    luaL_requiref(L, "orca.core", luaopen_orca_core, 1); lua_pop(L, 1);
    luaL_requiref(L, "orca.UIKit", luaopen_orca_UIKit, 1); lua_pop(L, 1);
    assert(luaL_dostring(L,
      "local ui = require 'orca.UIKit'\n"
      "local screen = ui.Screen { Width=320, Height=200 }\n"
      "local input = screen + ui.Input { Text='A😀BC', Cursor=5 }\n"
      "local password = screen + ui.Input { Type='Password', Text='sensitive' }\n"
      "return screen, input, password") == LUA_OK);
    struct Object *screen = luaX_checkObject(L, -3);
    struct Object *input = luaX_checkObject(L, -2);
    struct Object *password = luaX_checkObject(L, -1);
    (void)screen;

    Class textClientClass = NSClassFromString(@"OrcaTextClient");
    assert(textClientClass);
    NSObject *clientObject = [textClientClass new];
    id<NSTextInputClient> client = (id<NSTextInputClient>)clientObject;
    [clientObject setTarget:input];
    OBJ_SetFocus(input);

    check_range(client, NSMakeRange(3, 0), "UTF-16 caret after an emoji");
    NSRange actual = NSMakeRange(NSNotFound, 0);
    NSAttributedString *emoji = [client attributedSubstringForProposedRange:NSMakeRange(1, 2)
                                                                  actualRange:&actual];
    assert([emoji.string isEqualToString:@"😀"] && NSEqualRanges(actual, NSMakeRange(1, 2)));

    [client setMarkedText:@"に" selectedRange:NSMakeRange(1, 0)
          replacementRange:NSMakeRange(1, 2)];
    assert(client.hasMarkedText);
    assert([[clientObject string] isEqualToString:@"AにBC"]);
    assert(NSEqualRanges(client.markedRange, NSMakeRange(1, 1)));
    check_range(client, NSMakeRange(2, 0), "caret after marked text");
    assert(!strcmp(GetTextRun(input)->Text, "A😀BC")); // composition is only a preview
    [client unmarkText];
    assert(!client.hasMarkedText && !strcmp(GetTextRun(input)->Text, "AにBC"));

    [client insertText:@"🧪" replacementRange:NSMakeRange(1, 1)];
    assert(!strcmp(GetTextRun(input)->Text, "A🧪BC"));
    check_range(client, NSMakeRange(3, 0), "caret after committed emoji replacement");

    [client setMarkedText:@"候" selectedRange:NSMakeRange(1, 0)
          replacementRange:NSMakeRange(1, 2)];
    assert(client.hasMarkedText && !strcmp(GetTextRun(input)->Text, "A🧪BC"));
    [client doCommandBySelector:@selector(cancelOperation:)];
    assert(!client.hasMarkedText && [[clientObject string] isEqualToString:@"A🧪BC"]);
    check_range(client, NSMakeRange(1, 2), "cancel restores the replaced selection");

    OBJ_SetFocus(password);
    [clientObject setTarget:password];
    actual = NSMakeRange(NSNotFound, 0);
    assert([client attributedSubstringForProposedRange:NSMakeRange(0, 4) actualRange:&actual] == nil);
    assert(actual.location == NSNotFound);

    OBJ_SetFocus(NULL);
    [clientObject setTarget:NULL];
    [clientObject release];
    lua_close(L);
    puts("PASS: headless AppKit text input client UTF-16, composition and password privacy");
    return 0;
  }
}
