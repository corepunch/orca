// AppKit uses UTF-16 ranges. Orca keeps the committed UTF-8 string and the
// marked preview separate, so canceling a conversion preserves bindings.
#import <AppKit/AppKit.h>
#include <include/api.h>
#include <UIKit/UIKit.h>
#include <include/orca_input.h>

static NSString *
InputString(id value)
{
  return [value isKindOfClass:NSAttributedString.class] ? [value string] : value;
}

static int
InputBytes(NSString *string, NSUInteger index)
{
  return (int)[[string substringToIndex:MIN(index, string.length)] lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
}

static NSUInteger
InputUnits(char const *text, int bytes)
{
  return [[NSString alloc] initWithBytes:text length:bytes encoding:NSUTF8StringEncoding].length;
}

@interface OrcaTextClient : NSObject <NSTextInputClient>
@property(nonatomic) struct Object *target;
@property(nonatomic, weak) NSWindow *window;
@property(nonatomic) BOOL command;
@end

@implementation OrcaTextClient
- (struct Input *)editor
{
  return self.target && core_GetFocus() == self.target ? GetInput(self.target) : NULL;
}

- (NSString *)string
{
  struct Input *input = self.editor;
  if (!input) return @"";
  char const *text = input->_preview ?: GetTextRun(self.target)->Text;
  return text ? [NSString stringWithUTF8String:text] : @"";
}

- (BOOL)hasMarkedText
{
  struct Input *input = self.editor;
  return input && input->_preview;
}

- (NSRange)markedRange
{
  struct Input *input = self.editor;
  if (!input || !input->_preview) return NSMakeRange(NSNotFound, 0);
  return NSMakeRange(InputUnits(input->_preview, input->SelectionStart),
                     [NSString stringWithUTF8String:input->CompositionText].length);
}

- (NSRange)selectedRange
{
  struct Input *input = self.editor;
  if (!input) return NSMakeRange(NSNotFound, 0);
  if (input->_preview)
    return NSMakeRange(InputUnits(input->_preview, input->SelectionStart + input->_compositionCursor), 0);
  char const *text = GetTextRun(self.target)->Text ?: "";
  NSUInteger start = InputUnits(text, input->SelectionStart);
  return NSMakeRange(start, InputUnits(text, input->SelectionEnd) - start);
}

- (void)selectReplacement:(NSRange)range
{
  if (range.location == NSNotFound || NSEqualRanges(range, self.markedRange)) return;
  NSString *text = self.string;
  if (range.location > text.length || range.length > text.length - range.location) return;
  _SendMessage(self.target, Input, SelectText,
               .Start = InputBytes(text, range.location), .End = InputBytes(text, NSMaxRange(range)));
}

- (void)setMarkedText:(id)value selectedRange:(NSRange)selection replacementRange:(NSRange)range
{
  if (!self.editor) return;
  [self selectReplacement:range];
  NSString *text = InputString(value);
  _SendMessage(self.target, Input, UpdateCompositionText, .Text = text.UTF8String,
               .Cursor = InputBytes(text, NSMaxRange(selection)));
}

- (void)unmarkText
{
  if (self.hasMarkedText) _SendMessage(self.target, Input, CommitCompositionText);
}

- (void)insertText:(id)value replacementRange:(NSRange)range
{
  if (!self.editor) return;
  [self selectReplacement:range];
  NSString *text = InputString(value);
  if (!self.hasMarkedText && range.location == NSNotFound) {
    // Preserve native key and shortcut callbacks for ordinary printable keys.
    NSEvent *event = NSApp.currentEvent;
    if (event.type == NSEventTypeKeyDown && [text isEqualToString:event.characters] &&
        text.length == 1 && [text characterAtIndex:0] >= 32 && [text characterAtIndex:0] <= 126) {
      self.command = YES;
      return;
    }
  }
  _SendMessage(self.target, Input, CommitCompositionText, .Text = text.UTF8String);
}

- (void)doCommandBySelector:(SEL)selector
{
  if (selector == @selector(cancelOperation:) && self.hasMarkedText)
    _SendMessage(self.target, Input, CancelCompositionText);
  else self.command = YES;
}

- (NSArray<NSAttributedStringKey> *)validAttributesForMarkedText { return @[]; }

- (NSAttributedString *)attributedSubstringForProposedRange:(NSRange)range actualRange:(NSRangePointer)actual
{
  if (!self.editor || self.editor->Type == kInputTypePassword) return nil;
  NSString *text = self.string;
  if (range.location >= text.length) return nil;
  range.length = MIN(range.length, text.length - range.location);
  if (actual) *actual = range;
  return [[NSAttributedString alloc] initWithString:[text substringWithRange:range]];
}

- (NSUInteger)characterIndexForPoint:(NSPoint)point { return self.selectedRange.location; }

- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actual
{
  if (!self.editor) return NSZeroRect;
  if (actual) *actual = self.selectedRange;
  struct text_info *info = &GetTextRun(self.target)->_textinfo;
  float const *m = GetNode2D(self.target)->Matrix.v;
  float x = info->cursor.x + info->txInsets.left, y = info->cursor.y + info->txInsets.top;
  float height = MAX(1, info->cursor.height);
  NSRect rect = NSMakeRect(m[0]*x + m[4]*y + m[12],
    self.window.contentView.bounds.size.height - (m[1]*x + m[5]*y + m[13]) - height, 1, height);
  return [self.window convertRectToScreen:rect];
}
@end

static OrcaTextClient *client;
static NSTextInputContext *inputContext;
static id gestureMonitor;
static struct {
  bool active, magnify, rotate;
  float x, y;
} macGesture;

static void
MacPostGesture(NSEvent *event, uint32_t phase, float scale, float rotation)
{
  NSPoint point = event.locationInWindow;
  float y = event.window.contentView.bounds.size.height - point.y;
  float previousX = macGesture.active ? macGesture.x : point.x;
  float previousY = macGesture.active ? macGesture.y : y;
  axPostMessageOwnedW((struct AXmessage){ .message = kEventGesture,
    .gesture = { phase, point.x, y, previousX, previousY, scale, rotation } });
  if (phase == AX_GESTURE_BEGIN) macGesture.active = true;
  macGesture.x = point.x;
  macGesture.y = y;
}

void
ORCA_MacPrepareInput(void)
{
  if (!NSApp) return;
  if (!gestureMonitor) {
    gestureMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskMagnify | NSEventMaskRotate
      handler:^NSEvent *(NSEvent *event) {
        bool magnify = event.type == NSEventTypeMagnify;
        if (event.phase & (NSEventPhaseBegan | NSEventPhaseChanged)) {
          if (!macGesture.active) MacPostGesture(event, AX_GESTURE_BEGIN, 1, 0);
          if (magnify) macGesture.magnify = true;
          else macGesture.rotate = true;
          float scale = magnify ? 1 + event.magnification : 1;
          float angle = magnify ? 0 : -event.rotation * M_PI / 180;
          if (scale != 1 || angle) MacPostGesture(event, AX_GESTURE_UPDATE, scale, angle);
        }
        if (macGesture.active && (event.phase & NSEventPhaseCancelled)) {
          MacPostGesture(event, AX_GESTURE_CANCEL, 1, 0);
          macGesture.active = macGesture.magnify = macGesture.rotate = false;
        } else if (macGesture.active && (event.phase & NSEventPhaseEnded)) {
          if (magnify) macGesture.magnify = false;
          else macGesture.rotate = false;
          if (!macGesture.magnify && !macGesture.rotate) {
            MacPostGesture(event, AX_GESTURE_END, 1, 0);
            macGesture.active = false;
          }
        }
        return event;
      }];
  }
  if (client.target && client.target != core_GetFocus()) {
    client.target = NULL;
    [inputContext discardMarkedText];
    [inputContext deactivate];
  }
}

bool_t
ORCA_MacInterpretKey(struct AXmessage const *msg)
{
  NSEvent *event = NSApp.currentEvent;
  if (!event || event.type != NSEventTypeKeyDown || !event.window ||
      (__bridge void *)event.window != msg->target || (msg->wParam & (AX_MOD_CMD | AX_MOD_CTRL)))
    return FALSE;
  struct Object *focus = core_GetFocus();
  struct Input *input = GetInput(focus);
  if (!input || input->Type == kInputTypeRadio || input->Type == kInputTypeCheckbox) return FALSE;
  if (!client) {
    client = [OrcaTextClient new];
    inputContext = [[NSTextInputContext alloc] initWithClient:client];
  }
  if (client.target != focus) {
    client.target = focus;
    client.window = event.window;
    [inputContext activate];
  }
  client.command = NO;
  return [inputContext handleEvent:event] && !client.command;
}
