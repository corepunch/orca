#import <UIKit/UIView.h>
#import <UIKit/UITextView.h>
#import <UIKit/UIApplication.h>
#import <UIKit/NSTextContainer.h>
#include <include/api.h>
#include <include/renderer.h>
#include <core/core.h>
#include <generated/core/core.h>
#include <generated/UIKit/UIKit.h>
#include <libs/platform/ios/ios_local.h>
#include "ios_input.h"

float text_pos(struct EdgeShorthand padding, uint32_t align, float size, float space);

@interface OrcaInputTextView : UITextView
@end

@implementation OrcaInputTextView
- (BOOL)canBecomeFirstResponder { return YES; }
- (BOOL)pointInside:(CGPoint)point withEvent:(UIEvent *)event {
  (void)point; (void)event;
  return NO;
}
@end

@interface OrcaInputBridge : NSObject <UITextViewDelegate> {
  struct Object *_target;
  NSString *_committed;
  BOOL _composing;
  BOOL _syncing;
  UIKeyboardType _keyboardType;
  BOOL _secure;
}
@property(nonatomic, retain) OrcaInputTextView *view;
- (void)update:(struct Object *)focus input:(struct Input *)input keyboardType:(UIKeyboardType)keyboardType secure:(BOOL)secure;
- (void)clear;
@end

static OrcaInputBridge *input_bridge;

static NSString *
Input_String(char const *text)
{
  return text ? [NSString stringWithUTF8String:text] : @"";
}

static int
Input_UTF8Offset(NSString *text, NSUInteger utf16Offset)
{
  NSUInteger length = MIN(utf16Offset, text.length);
  return (int)[[text substringToIndex:length] lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
}

static NSUInteger
Input_UTF16Offset(NSString *text, int byteOffset)
{
  NSUInteger offset = 0;
  int bytes = MAX(byteOffset, 0);
  while (offset < text.length) {
    NSRange range = [text rangeOfComposedCharacterSequenceAtIndex:offset];
    NSUInteger next = NSMaxRange(range);
    int nextBytes = (int)[[text substringWithRange:range] lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    if (nextBytes >= bytes) return nextBytes == bytes ? next : range.location;
    bytes -= nextBytes;
    offset = next;
  }
  return text.length;
}

static void
Input_Diff(NSString *before, NSString *after, int *start, int *end, NSString **replacement)
{
  NSUInteger prefix = 0;
  NSUInteger common = MIN(before.length, after.length);
  while (prefix < common) {
    NSRange a = [before rangeOfComposedCharacterSequenceAtIndex:prefix];
    NSRange b = [after rangeOfComposedCharacterSequenceAtIndex:prefix];
    NSString *left = [before substringWithRange:a], *right = [after substringWithRange:b];
    if (![left isEqualToString:right]) break;
    prefix = NSMaxRange(a);
  }

  NSUInteger aEnd = before.length, bEnd = after.length;
  while (aEnd > prefix && bEnd > prefix) {
    NSRange a = [before rangeOfComposedCharacterSequenceAtIndex:aEnd - 1];
    NSRange b = [after rangeOfComposedCharacterSequenceAtIndex:bEnd - 1];
    NSString *left = [before substringWithRange:a], *right = [after substringWithRange:b];
    if (![left isEqualToString:right] || a.location < prefix || b.location < prefix) break;
    aEnd = a.location;
    bEnd = b.location;
  }
  *start = Input_UTF8Offset(before, prefix);
  *end = Input_UTF8Offset(before, aEnd);
  *replacement = [after substringWithRange:NSMakeRange(prefix, bEnd - prefix)];
}

static CGRect
Input_TransformBounds(struct Node2D *node)
{
  float width = Node2D_GetFrame(node, kBox3FieldWidth);
  float height = Node2D_GetFrame(node, kBox3FieldHeight);
  struct vec3 corners[] = {
    MAT4_MultiplyVector3D(&node->Matrix, &(struct vec3){ 0, 0, 0 }),
    MAT4_MultiplyVector3D(&node->Matrix, &(struct vec3){ width, 0, 0 }),
    MAT4_MultiplyVector3D(&node->Matrix, &(struct vec3){ 0, height, 0 }),
    MAT4_MultiplyVector3D(&node->Matrix, &(struct vec3){ width, height, 0 }),
  };
  float left = corners[0].x, right = left, top = corners[0].y, bottom = top;
  for (int i = 1; i < 4; i++) {
    left = MIN(left, corners[i].x); right = MAX(right, corners[i].x);
    top = MIN(top, corners[i].y); bottom = MAX(bottom, corners[i].y);
  }
  return CGRectMake(left, top, MAX(right - left, 1), MAX(bottom - top, 1));
}

static CGPoint
Input_CaretPoint(struct Object *object, struct Input *input, struct TextRun *run)
{
  struct Node2D *node = GetNode2D(object);
  struct TextBlockConcept *concept = GetTextBlockConcept(object);
  struct text_info *info = &run->_textinfo;
  struct EdgeShorthand horizontal = node->_node->Padding.Axis[0];
  struct EdgeShorthand vertical = node->_node->Padding.Axis[1];
  float width = Node2D_GetFrame(node, kBox3FieldWidth);
  float height = Node2D_GetFrame(node, kBox3FieldHeight);
  float x = info->cursor.x + info->txInsets.left +
    text_pos(horizontal, concept->TextHorizontalAlignment, info->txWidth, width);
  float y = info->cursor.y + info->txInsets.top +
    text_pos(vertical, concept->TextVerticalAlignment, info->txHeight, height);
  (void)input;
  struct vec3 point = MAT4_MultiplyVector3D(&node->Matrix, &(struct vec3){ x, y, 0 });
  return CGPointMake(point.x, point.y);
}

static NSRange
Input_NativeSelection(struct Input *input, NSString *text)
{
  int start = input->SelectionStart, end = input->SelectionEnd;
  if (start == end && input->Cursor != start) start = end = input->Cursor;
  NSUInteger nativeStart = Input_UTF16Offset(text, start);
  NSUInteger nativeEnd = Input_UTF16Offset(text, end);
  return NSMakeRange(MIN(nativeStart, nativeEnd), MAX(nativeStart, nativeEnd) - MIN(nativeStart, nativeEnd));
}

@implementation OrcaInputBridge
- (void)sendCancelComposition
{
  if (!_target || !_composing) return;
  OBJ_SendMessageW(_target, ID_Input_CancelCompositionText, 0, NULL);
  _composing = NO;
}

- (void)sendCommitFromText:(NSString *)text
{
  int start = 0, end = 0;
  NSString *replacement = @"";
  BOOL wasComposing = _composing;
  Input_Diff(_committed ?: @"", text ?: @"", &start, &end, &replacement);
  if (start == end && replacement.length == 0) {
    OBJ_SendMessageW(_target, ID_Input_CancelCompositionText, 0, NULL);
  } else {
    if (!wasComposing) {
      struct Input_SelectTextEventArgs selection = { .Start = start, .End = end };
      OBJ_SendMessageW(_target, ID_Input_SelectText, 0, (lParam_t)&selection);
    }
    struct Input_CommitCompositionTextEventArgs args = { .Text = replacement.UTF8String };
    OBJ_SendMessageW(_target, ID_Input_CommitCompositionText, 0, (lParam_t)&args);
  }
  [_committed release];
  _committed = [(text ?: @"") copy];
  _composing = NO;
}

- (void)update:(struct Object *)focus input:(struct Input *)input keyboardType:(UIKeyboardType)keyboardType secure:(BOOL)secure
{
  if (!focus || !input || input->Type == kInputTypeCheckbox || input->Type == kInputTypeRadio || !GetTextRun(focus)) {
    [self clear];
    return;
  }
  if (_target != focus) {
    [self clear];
    _target = focus;
    OBJ_AddRef(_target);
    struct TextRun *run = GetTextRun(focus);
    _committed = [Input_String(run->Text) copy];
    self.view = [[[OrcaInputTextView alloc] initWithFrame:CGRectZero] autorelease];
    self.view.delegate = self;
    self.view.secureTextEntry = secure;
    self.view.editable = YES;
    self.view.selectable = YES;
    self.view.scrollEnabled = NO;
    self.view.backgroundColor = UIColor.clearColor;
    self.view.opaque = NO;
    self.view.alpha = 0.01;
    self.view.textColor = UIColor.clearColor;
    self.view.tintColor = UIColor.clearColor;
    self.view.font = [UIFont systemFontOfSize:MAX(run->Font.Size, 12)];
    self.view.textContainerInset = UIEdgeInsetsZero;
    self.view.textContainer.lineFragmentPadding = 0;
    self.view.autocorrectionType = UITextAutocorrectionTypeNo;
    self.view.spellCheckingType = UITextSpellCheckingTypeNo;
    self.view.autocapitalizationType = UITextAutocapitalizationTypeNone;
    [ios_view addSubview:self.view];
    _syncing = YES;
    self.view.text = _committed;
    self.view.selectedRange = Input_NativeSelection(input, _committed);
    _syncing = NO;
  }

  self.view.keyboardType = keyboardType;
  if (self.view.secureTextEntry != secure) self.view.secureTextEntry = secure;
  self.view.textContentType = secure ? UITextContentTypePassword : nil;
  self.view.autocorrectionType = secure ? UITextAutocorrectionTypeNo : UITextAutocorrectionTypeDefault;
  self.view.spellCheckingType = secure ? UITextSpellCheckingTypeNo : UITextSpellCheckingTypeDefault;
  self.view.returnKeyType = input->Multiline ? UIReturnKeyDefault : UIReturnKeyDone;

  struct TextRun *run = GetTextRun(focus);
  NSString *engineText = Input_String(run->Text);
  if (!_composing && ![self.view.text isEqualToString:engineText]) {
    _syncing = YES;
    self.view.text = engineText;
    self.view.selectedRange = Input_NativeSelection(input, engineText);
    _syncing = NO;
    [_committed release];
    _committed = [engineText copy];
  }
  if (!_composing) {
    NSRange engineSelection = Input_NativeSelection(input, engineText);
    if (!NSEqualRanges(self.view.selectedRange, engineSelection)) {
      _syncing = YES;
      self.view.selectedRange = engineSelection;
      _syncing = NO;
    }
  }

  CGRect frame = Input_TransformBounds(GetNode2D(focus));
  CGPoint engineCaret = Input_CaretPoint(focus, input, run);
  self.view.frame = frame;
  UITextPosition *position = [self.view positionFromPosition:self.view.beginningOfDocument
                                                       offset:(NSInteger)self.view.selectedRange.location];
  CGRect nativeCaret = [self.view caretRectForPosition:position];
  self.view.frame = CGRectOffset(frame, engineCaret.x - (frame.origin.x + nativeCaret.origin.x),
                                      engineCaret.y - (frame.origin.y + nativeCaret.origin.y));
  if (_keyboardType != keyboardType || _secure != secure) {
    _keyboardType = keyboardType;
    _secure = secure;
    if (self.view.isFirstResponder) [self.view reloadInputViews];
  }
  if (!self.view.isFirstResponder && self.view.window &&
      UIApplication.sharedApplication.applicationState == UIApplicationStateActive)
    [self.view becomeFirstResponder];
}

- (void)clear
{
  [self sendCancelComposition];
  if (self.view.isFirstResponder) [self.view resignFirstResponder];
  self.view.delegate = nil;
  _syncing = YES;
  self.view.text = @"";
  _syncing = NO;
  [self.view removeFromSuperview];
  self.view = nil;
  if (_target) OBJ_ReleaseRef(_target);
  _target = NULL;
  [_committed release];
  _committed = nil;
  _composing = _syncing = NO;
  _keyboardType = (UIKeyboardType)-1;
  _secure = NO;
}

- (BOOL)textView:(UITextView *)textView shouldChangeTextInRange:(NSRange)range replacementText:(NSString *)replacementText
{
  (void)range;
  if (!_target || core_GetFocus() != _target) return NO;
  struct Input *input = GetInput(_target);
  if (input && !input->Multiline && [replacementText rangeOfCharacterFromSet:[NSCharacterSet newlineCharacterSet]].location != NSNotFound) {
    struct Node_KeyMessageEventArgs args = { .keyCode = AX_KEY_ENTER };
    OBJ_SendMessageW(_target, ID_Node_KeyDown, 0, (lParam_t)&args);
    return NO;
  }
  (void)textView;
  return YES;
}

- (void)textViewDidChange:(UITextView *)textView
{
  if (_syncing || !_target || core_GetFocus() != _target) return;
  UITextRange *marked = textView.markedTextRange;
  if (marked) {
    NSString *markedText = [textView textInRange:marked] ?: @"";
    UITextRange *selection = textView.selectedTextRange;
    NSInteger selected = selection
      ? [textView offsetFromPosition:marked.start toPosition:selection.start] : -1;
    struct Input_UpdateCompositionTextEventArgs args = {
      .Text = markedText.UTF8String,
      .Cursor = selected < 0 ? -1 : Input_UTF8Offset(markedText, (NSUInteger)selected),
    };
    OBJ_SendMessageW(_target, ID_Input_UpdateCompositionText, 0, (lParam_t)&args);
    _composing = YES;
    return;
  }
  NSString *text = textView.text ?: @"";
  if (_composing && [text isEqualToString:_committed]) {
    [self sendCancelComposition];
    return;
  }
  if (![text isEqualToString:_committed]) [self sendCommitFromText:text];
}

- (void)textViewDidChangeSelection:(UITextView *)textView
{
  if (_syncing || _composing || !_target || core_GetFocus() != _target || textView.markedTextRange) return;
  if (![textView.text isEqualToString:_committed]) return;
  NSString *text = textView.text ?: @"";
  NSRange range = textView.selectedRange;
  struct Input_SelectTextEventArgs args = {
    .Start = Input_UTF8Offset(text, range.location),
    .End = Input_UTF8Offset(text, NSMaxRange(range)),
  };
  OBJ_SendMessageW(_target, ID_Input_SelectText, 0, (lParam_t)&args);
}

- (void)dealloc
{
  [self clear];
  [_view release];
  [super dealloc];
}
@end

void ORCA_IOS_Input_Update(struct Object *focus, struct Input *input, int keyboardType, bool_t secure)
{
  if (!input_bridge) input_bridge = [OrcaInputBridge new];
  [input_bridge update:focus input:input keyboardType:(UIKeyboardType)keyboardType secure:secure];
}

void ORCA_IOS_Input_Clear(void)
{
  [input_bridge clear];
}
