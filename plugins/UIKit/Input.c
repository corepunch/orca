#include "Layout.h"
#include "UIKit_message.h"
#include <limits.h>
#include <include/orca.h>

#include <UIKit/UIKit.h>
#include <include/renderer_font.h>
#include "TextBlockText.h"

static void
Input_CancelPressTimer(struct Object *object, struct Input *input)
{
  if (input->_pressTimer > 0) {
    OBJ_CancelTimer(object, input->_pressTimer);
    input->_pressTimer = 0;
  }
}

static void
Input_PostCursorMoved(struct Object *object, struct Input *input)
{
  struct Input_CursorMovedEventArgs args = { .Cursor = input->Cursor };
  axPostMessageDataW(object, ID_Input_CursorMoved, 0, &args, sizeof(args));
}

HANDLER(TextBlockConcept, TextBlockConcept, MakeText);

float
text_pos(struct EdgeShorthand padding, uint32_t align, float size, float space);

HANDLER(Input, Node2D, DrawForeground)
{
  struct TextRun *pTextRun = GetTextRun(hObject);
  struct Node2D *pNode2D = GetNode2D(hObject);
  struct TextBlockConcept *pTextBlockConcept = GetTextBlockConcept(hObject);

  struct ViewEntity entity;

  if (core_GetFocus() == hObject) {
    memset(&entity, 0, sizeof(entity));
    Node2D_GetViewEntity(pNode2D, &entity, NULL, &pDrawForeground->brush);
    memset(&entity.borderWidth, 0, sizeof(entity.borderWidth));
    memset(&entity.radius, 0, sizeof(entity.radius));
    entity.bbox = BOX3_FromRect(pTextRun->_textinfo.cursor);
    struct vec3 inset = {
      pTextRun->_textinfo.txInsets.left,
      pTextRun->_textinfo.txInsets.top,
      0,
    };
    entity.bbox.min = VEC3_Add(&entity.bbox.min, &inset);
    entity.bbox.max = VEC3_Add(&entity.bbox.max, &inset);
    float offset_x = text_pos(NODE2D_FRAME(pNode2D, Padding, 0),
                              pTextBlockConcept->TextHorizontalAlignment,
                              pTextRun->_textinfo.txWidth,
                              Node2D_GetFrame(pNode2D, kBox3FieldWidth));
    float offset_y = text_pos(NODE2D_FRAME(pNode2D, Padding, 1),
                              pTextBlockConcept->TextVerticalAlignment,
                              pTextRun->_textinfo.txHeight,
                              Node2D_GetFrame(pNode2D, kBox3FieldHeight));
    struct vec3 offset = { offset_x, offset_y, 0 };
    entity.bbox.min = VEC3_Add(&entity.bbox.min, &offset);
    entity.bbox.max = VEC3_Add(&entity.bbox.max, &offset);

    R_DrawEntity(pDrawForeground->viewdef, &entity);
  }

  /* Legacy checkbox Input: the box is the node's CSS background and border;
     the checked mark is an inset square in the foreground color. */
  if (pInput->Type == kInputTypeCheckbox && pInput->Checked) {
    memset(&entity, 0, sizeof(entity));
    Node2D_GetViewEntity(pNode2D, &entity, NULL, &pDrawForeground->brush);
    float w = Node2D_GetFrame(pNode2D, kBox3FieldWidth), h = Node2D_GetFrame(pNode2D, kBox3FieldHeight);
    float inset = MIN(w, h) / 4;
    entity.bbox.min = VEC3_Add(&entity.bbox.min, &(struct vec3){ inset, inset, 0 });
    entity.bbox.max = VEC3_Add(&entity.bbox.min, &(struct vec3){ w - 2 * inset, h - 2 * inset, 0 });
    entity.radius = (struct vec4){2, 2, 2, 2};
    entity.borderWidth = (struct vec4){0, 0, 0, 0};
    entity.material.color = pDrawForeground->brush.Color;
    entity.material.opacity = pNode2D->_opacity;
    entity.material.blendMode = BLEND_MODE_ALPHA;
    entity.material.texture = NULL;
    R_DrawEntity(pDrawForeground->viewdef, &entity);
  }
  return FALSE;
}

static size_t
Input_CharacterCount(char const *text, size_t bytes)
{
  size_t count = 0;
  for (size_t i = 0; i < bytes; i++)
    if (((unsigned char)text[i] & 0xc0) != 0x80) count++;
  return count;
}

/* Byte offset of the previous (dir < 0) or next character boundary from
 * cursor, treating a whole emoji sequence as one character. */
static int
Input_Step(char const *text, int cursor, int dir)
{
  int i = 0;
  while (text[i]) {
    int n = (int)Font_EmojiLength(text + i);
    if (!n) for (n = 1; text[i + n] && ((unsigned char)text[i + n] & 0xc0) == 0x80; n++);
    if (dir < 0 && i + n >= cursor) return i;
    if (dir > 0 && i + n > cursor) return i + n;
    i += n;
  }
  return dir < 0 ? 0 : i;
}

static int
Input_UTF16Units(char const *text, int start, int end)
{
  int units = 0;
  for (int i = start; i < end;) {
    unsigned char c = (unsigned char)text[i];
    int bytes = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : 4;
    units += bytes == 4 ? 2 : 1;
    i += bytes;
  }
  return units;
}

static int
Input_SurroundingBoundary(char const *text, int cursor, int requested, int direction,
                          bool_t codePoints)
{
  int boundary = cursor, used = 0;
  while (used < requested) {
    int next = Input_Step(text, boundary, direction);
    if (next == boundary) break;
    used += codePoints ? Input_CharacterCount(text + MIN(boundary, next),
                                                next > boundary ? next - boundary : boundary - next) :
      (direction < 0 ? Input_UTF16Units(text, next, boundary) :
                       Input_UTF16Units(text, boundary, next));
    boundary = next;
  }
  return boundary;
}

static char const *
Input_Text(struct Object *object)
{
  char const *text = GetTextRun(object)->Text;
  return text ? text : "";
}

static int
Input_Boundary(char const *text, int index)
{
  if (index <= 0) return 0;
  if (index >= strlen(text)) return (int)strlen(text);
  return Input_Step(text, index + 1, -1);
}

static void
Input_Selection(struct Object *object, struct Input *input, int anchor, int cursor)
{
  char const *text = Input_Text(object);
  anchor = Input_Boundary(text, anchor);
  cursor = Input_Boundary(text, cursor);
  int start = MIN(anchor, cursor), end = MAX(anchor, cursor);
  bool_t had = input->SelectionStart != input->SelectionEnd;
  bool_t moved = cursor != input->Cursor;
  bool_t changed = start != input->SelectionStart || end != input->SelectionEnd;
  input->_anchor = anchor;
  input->_selecting = TRUE;
  if (moved) PROP_SetValue(OBJ_FindLongProperty(object, ID_Input_Cursor), &cursor);
  if (changed) {
    PROP_SetValue(OBJ_FindLongProperty(object, ID_Input_SelectionStart), &start);
    PROP_SetValue(OBJ_FindLongProperty(object, ID_Input_SelectionEnd), &end);
  }
  input->_selecting = FALSE;
  if (changed && (had || start != end)) {
    if (!had) axPostMessageW(object, ID_Input_SelectionStarted, 0, NULL);
    struct Input_SelectionChangedEventArgs range = { .Start = start, .End = end };
    axPostMessageDataW(object, ID_Input_SelectionChanged, 0, &range, sizeof(range));
    if (start == end) axPostMessageW(object, ID_Input_SelectionCleared, 0, NULL);
  }
  if (moved) Input_PostCursorMoved(object, input);
  if (moved || changed) OBJ_SetDirty(object);
}

static void
Input_Enter(struct Object *object, struct Input *input)
{
  if (input->_editing || input->Type == kInputTypeCheckbox || input->Type == kInputTypeRadio) return;
  if (input->SelectionStart == input->SelectionEnd)
    Input_Selection(object, input, input->Cursor, input->Cursor);
  input->_editing = TRUE;
  axPostMessageW(object, ID_Input_EnteredEditingState, 0, NULL);
  axPostMessageW(object, ID_Input_InputMethodAvailable, 0, NULL);
}

/* The display and the committed value use separate buffers. Never cut a
   UTF-8 character to fit a fixed-size edit or native key event payload. */
static char *
Input_Splice(char const *text, int start, int end, char const *insert)
{
  size_t added = strlen(insert), size = strlen(text) - (end - start);
  if (added > INT_MAX || size > INT_MAX - added) return NULL;
  char *result = malloc(size + added + 1);
  if (!result) return NULL;
  memcpy(result, text, start);
  memcpy(result + start, insert, added);
  strcpy(result + start + added, text + end);
  return result;
}

static void
Input_EndComposition(struct Object *object, struct Input *input, bool_t cancel)
{
  if (!input->_preview) return;
  free(input->_preview);
  input->_preview = NULL;
  PROP_SetStringValue(OBJ_FindLongProperty(object, ID_Input_CompositionText), NULL);
  if (cancel) axPostMessageW(object, ID_Input_TextCompositionCanceled, 0, NULL);
  OBJ_SetDirty(object);
}

static void
Input_Replace(struct Object *object, struct Input *input, int start, int end,
              char const *insert, int cursor, bool_t commit)
{
  char const *text = Input_Text(object);
  start = Input_Boundary(text, start);
  end = MAX(start, Input_Boundary(text, end));
  char *result = Input_Splice(text, start, end, insert);
  if (!result) return;
  int caret = start + (cursor < 0 ? (int)strlen(insert) : Input_Boundary(insert, cursor));
  bool_t changed = strcmp(result, text) != 0;
  if (commit || input->_preview) {
    struct Input_CompositionTextCommittedEventArgs args = { .Text = insert };
    axPostMessageDataW(object, ID_Input_CompositionTextCommitted, 0, &args, sizeof(args));
    Input_EndComposition(object, input, FALSE);
  }
  if (changed) {
    if (core_GetFocus() == object) Input_Enter(object, input);
    if (input->_editing && !input->_modified) {
      input->_modified = TRUE;
      axPostMessageW(object, ID_Input_EditingStarted, 0, NULL);
    }
    input->_selecting = TRUE;
    PROP_SetStringValue(OBJ_FindLongProperty(object, ID_TextRun_Text), result);
    input->_selecting = FALSE;
    struct Input_TextChangedEventArgs args = { .Text = result };
    axPostMessageDataW(object, ID_Input_TextChanged, 0, &args, sizeof(args));
  }
  free(result);
  Input_Selection(object, input, caret, caret);
}

static void
Input_Insert(struct Object *object, struct Input *input, char const *text)
{
  Input_Replace(object, input, input->SelectionStart, input->SelectionEnd, text, -1, FALSE);
}

HANDLER(Input, Input, UpdateCompositionText)
{
  char const *text = pUpdateCompositionText->Text;
  if (!text || !*text) {
    Input_EndComposition(hObject, pInput, TRUE);
    return TRUE;
  }
  char *preview = Input_Splice(Input_Text(hObject), pInput->SelectionStart, pInput->SelectionEnd, text);
  if (!preview) return FALSE;
  free(pInput->_preview);
  pInput->_preview = preview;
  int cursor = pUpdateCompositionText->Cursor;
  pInput->_compositionCursor = cursor < 0 ? (int)strlen(text) : Input_Boundary(text, cursor);
  if (!pInput->CompositionText || strcmp(pInput->CompositionText, text)) {
    PROP_SetStringValue(OBJ_FindLongProperty(hObject, ID_Input_CompositionText), text);
    struct Input_CompositionTextChangedEventArgs args = { .Text = text };
    axPostMessageDataW(hObject, ID_Input_CompositionTextChanged, 0, &args, sizeof(args));
  }
  OBJ_SetDirty(hObject);
  return TRUE;
}

HANDLER(Input, Input, CommitCompositionText)
{
  char const *text = pCommitCompositionText && pCommitCompositionText->Text ?
    pCommitCompositionText->Text : pInput->CompositionText;
  if (text) {
    int cursor = pCommitCompositionText && pCommitCompositionText->UseCursor ? pCommitCompositionText->Cursor : -1;
    Input_Replace(hObject, pInput, pInput->SelectionStart, pInput->SelectionEnd, text, cursor, TRUE);
  }
  return TRUE;
}

HANDLER(Input, Input, CancelCompositionText)
{
  Input_EndComposition(hObject, pInput, TRUE);
  return TRUE;
}

HANDLER(Input, Input, SelectText)
{
  Input_EndComposition(hObject, pInput, TRUE);
  Input_Selection(hObject, pInput, pSelectText->Start, pSelectText->End);
  return TRUE;
}

HANDLER(Input, Input, DeleteSurroundingText)
{
  int before = MAX(0, pDeleteSurroundingText->Before);
  int after = MAX(0, pDeleteSurroundingText->After);
  bool_t codePoints = pDeleteSurroundingText->CodePoints;
  if (pInput->_preview) {
    char *text = strdup(pInput->CompositionText ? pInput->CompositionText : "");
    if (!text) return FALSE;
    int cursor = Input_Boundary(text, pInput->_compositionCursor);
    int start = Input_SurroundingBoundary(text, cursor, before, -1, codePoints);
    int end = Input_SurroundingBoundary(text, cursor, after, 1, codePoints);
    char *updated = Input_Splice(text, start, end, "");
    free(text);
    if (!updated) return FALSE;
    struct Input_UpdateCompositionTextEventArgs args = {
      .Text = updated, .Cursor = start
    };
    Input_UpdateCompositionText(hObject, pInput, 0, &args);
    free(updated);
    return TRUE;
  }
  int start = pInput->SelectionStart, end = pInput->SelectionEnd;
  if (start == end) {
    int cursor = Input_Boundary(Input_Text(hObject), pInput->Cursor);
    start = Input_SurroundingBoundary(Input_Text(hObject), cursor, before, -1, codePoints);
    end = Input_SurroundingBoundary(Input_Text(hObject), cursor, after, 1, codePoints);
  }
  if (end > start) Input_Replace(hObject, pInput, start, end, "", -1, FALSE);
  return TRUE;
}

HANDLER(Input, Input, SelectAll)
{
  Input_EndComposition(hObject, pInput, TRUE);
  Input_Selection(hObject, pInput, 0, (int)strlen(Input_Text(hObject)));
  return TRUE;
}

HANDLER(Input, Input, ClearSelection)
{
  Input_EndComposition(hObject, pInput, TRUE);
  Input_Selection(hObject, pInput, pInput->Cursor, pInput->Cursor);
  return TRUE;
}

HANDLER(Input, Input, StartEditing)
{
  OBJ_SetFocus(hObject);
  return TRUE;
}

HANDLER(Input, Input, FinishEditing)
{
  if (pInput->_preview) Input_Insert(hObject, pInput, pInput->CompositionText);
  if (core_GetFocus() == hObject) OBJ_SetFocus(NULL);
  return TRUE;
}

HANDLER(Input, Object, Destroy)
{
  free(pInput->_preview);
  pInput->_preview = NULL;
  return FALSE;
}

bool_t
Input_GetHighlight(struct Object *object, struct vec2 *range)
{
  struct Input *input = GetInput(object);
  if (!input || core_GetFocus() != object) return FALSE;
  char const *text = input->_preview ? input->_preview : Input_Text(object);
  int start = input->SelectionStart;
  int end = input->_preview ? start + (int)strlen(input->CompositionText) : input->SelectionEnd;
  if (end <= start) return FALSE;
  *range = (struct vec2){ Input_CharacterCount(text, start), Input_CharacterCount(text, end) };
  return TRUE;
}

static void
Input_MaskText(struct TextBlockText *text)
{
  uint32_t first = text->placeholder ? 1 : 0;
  size_t capacity = 0;
  for (uint32_t i = first; i < text->numTextRuns; i++)
    capacity += strlen(text->run[i].string ? text->run[i].string : "") + 1;
  if (capacity > text->displayCapacity) {
    char *buffer = realloc(text->displayBuffer, capacity);
    if (!buffer) {
      // Never fall back to the unmasked runs if allocation fails.
      text->numTextRuns = 0;
      return;
    }
    text->displayBuffer = buffer;
    text->displayCapacity = capacity;
  }
  char *output = text->displayBuffer;
  for (uint32_t i = first; i < text->numTextRuns; i++) {
    char const *source = text->run[i].string ? text->run[i].string : "";
    size_t count = Input_CharacterCount(source, strlen(source));
    memset(output, '*', count);
    output[count] = 0;
    text->run[i].string = output;
    output += count + 1;
  }
}

HANDLER(Input, TextBlockConcept, MakeText)
{
  struct TextBlockConcept *concept = GetTextBlockConcept(hObject);
  TextBlockConcept_MakeText(hObject, concept, wParam, pMakeText);
  struct TextBlockText *display = concept->_text;
  char const *text = Input_Text(hObject);
  int cursor = Input_Boundary(text, pInput->Cursor);
  if (pInput->_preview) {
    display->placeholder = FALSE;
    display->run[0].string = text = pInput->_preview;
    cursor = pInput->SelectionStart + pInput->_compositionCursor;
  }
  // Editing uses byte offsets; text layout tracks Unicode codepoints.
  display->cursor = Input_CharacterCount(text, cursor);
  if (pInput->Type == kInputTypePassword)
    Input_MaskText(display);
  return TRUE;
}

static bool_t
Input_CanTabTo(struct Object *object)
{
  if (!(OBJ_GetFlags(object) & OF_TABSTOP)) return FALSE;
  for (struct Object *ancestor = object; ancestor; ancestor = OBJ_GetParent(ancestor))
    if (OBJ_GetFlags(ancestor) & OF_DISABLED) return FALSE;
  return TRUE;
}

static struct Object *
_FindNextTabStop(struct Object *hObject)
{
  struct Object *hOther;
  FOR_EACH_OBJECT(hChild, hObject)
  {
    if (Input_CanTabTo(hChild))
      return hChild;
    if ((hOther = _FindNextTabStop(hChild)))
      return hOther;
  }
  return NULL;
}

struct Object *
_NextTabStop(struct Object *hObject)
{
  for (struct Object *p = hObject, *r; p; p = OBJ_GetParent(p)) {
    for (struct Object *n = p; n; n = OBJ_GetNext(n)) {
      if (n != p && Input_CanTabTo(n))
        return n;
      if ((r = _FindNextTabStop(n)))
        return r;
    }
  }
  return NULL;
}

HANDLER(Input, Node, KeyDown)
{
  char const *text = Input_Text(hObject);
  int cursor = Input_Boundary(text, pInput->Cursor);
  int start = pInput->SelectionStart, end = pInput->SelectionEnd;
  bool_t extend = (pKeyDown->modifiers & AX_MOD_SHIFT) != 0;
  if (pInput->_preview) {
    if (pKeyDown->keyCode == AX_KEY_ESCAPE) Input_EndComposition(hObject, pInput, TRUE);
    else if (pKeyDown->keyCode == AX_KEY_ENTER) Input_Insert(hObject, pInput, pInput->CompositionText);
    else return FALSE;
    return TRUE;
  }
  switch (pKeyDown->keyCode) {
    case 'a':
    case 'A':
      if (!(pKeyDown->modifiers & (AX_MOD_CTRL | AX_MOD_CMD))) return FALSE;
      Input_Selection(hObject, pInput, 0, (int)strlen(text));
      return TRUE;
    case AX_KEY_BACKSPACE:
    case AX_KEY_DEL:
      if (start == end) {
        if (pKeyDown->keyCode == AX_KEY_BACKSPACE) start = Input_Step(text, cursor, -1);
        else end = Input_Step(text, cursor, 1);
      }
      if (end > start) Input_Replace(hObject, pInput, start, end, "", -1, FALSE);
      return TRUE;
    case AX_KEY_ESCAPE:
      OBJ_SetFocus(NULL);
      return TRUE;
    case AX_KEY_TAB: {
      struct Object *a = _FindNextTabStop(hObject);
      OBJ_SetFocusWithReason(a ? a : _NextTabStop(hObject), kFocusReasonFocusChainNavigation);
      return TRUE;
    }
    case AX_KEY_ENTER:
      axPostMessageW(hObject, ID_Input_InputMethodAction, 0, NULL);
      if (pInput->Multiline) Input_Insert(hObject, pInput, "\n");
      else {
        struct Input_SubmitEventArgs args = { .Text = text };
        axPostMessageDataW(hObject, ID_Input_Submit, 0, &args, sizeof(args));
        OBJ_SetFocus(NULL);
      }
      return TRUE;
    case AX_KEY_LEFTARROW:
      cursor = !extend && start != end ? start : Input_Step(text, cursor, -1);
      break;
    case AX_KEY_RIGHTARROW:
      cursor = !extend && start != end ? end : Input_Step(text, cursor, 1);
      break;
    case AX_KEY_END:
    case AX_KEY_UPARROW:
      cursor = (int)strlen(text);
      break;
    case AX_KEY_HOME:
    case AX_KEY_DOWNARROW:
      cursor = 0;
      break;
    default:
      return FALSE;
  }
  Input_Selection(hObject, pInput, extend ? pInput->_anchor : cursor, cursor);
  return TRUE;
}

HANDLER(Input, Node, TextInput)
{
  char fallback[] = { pTextInput->character, 0 };
  char const *text = pTextInput->text && *pTextInput->text ? pTextInput->text : fallback;
  unsigned char first = (unsigned char)*text;
  if (first >= 32 && first != 127) Input_Insert(hObject, pInput, text);
  return TRUE;
}

HANDLER(Input, Node2D, MeasureOverride)
{
  if (pInput->Type == kInputTypeCheckbox) {
    return Layout_Return(pMeasureOverride, 16, 16);
  } else {
    return 0; // Pass through to TextBlock
  }
}

HANDLER(Input, Node, KillFocus)
{
  Input_EndComposition(hObject, pInput, TRUE);
  if (pInput->_editing) {
    pInput->_editing = FALSE;
    if (pInput->_modified) axPostMessageW(hObject, ID_Input_EditingFinished, 0, NULL);
    pInput->_modified = FALSE;
    axPostMessageW(hObject, ID_Input_InputMethodUnavailable, 0, NULL);
    axPostMessageW(hObject, ID_Input_LeftEditingState, 0, NULL);
  }
  SV_PostMessage(hObject, "Input", 0, 0);
  return FALSE;
}

HANDLER(Input, Node, SetFocus)
{
  Input_Enter(hObject, pInput);
  return FALSE;
}

/* Byte offset of the codepoint index, snapped back to a whole character so
 * the caret never lands inside an emoji sequence. */
static int
Input_ByteOffset(char const *text, uint32_t characters)
{
  int bytes = 0;
  for (uint32_t seen = 0; text[bytes]; bytes++) {
    if (((unsigned char)text[bytes] & 0xc0) != 0x80 && seen++ == characters) break;
  }
  int boundary = 0;
  while (text[boundary]) {
    int next = Input_Step(text, boundary, 1);
    if (next > bytes) break;
    boundary = next;
  }
  return boundary;
}

/* Tap or drag places the caret under the pointer (screen coordinates), like a native text field;
 * a phone has no arrow keys to fix a typo in the middle. */
static void
Input_PlaceCaret(struct Object *hObject, struct Input *pInput, float x, float y, bool_t extend)
{
  if (pInput->Type == kInputTypeCheckbox || pInput->Type == kInputTypeRadio) return;
  struct TextBlockConcept *concept = GetTextBlockConcept(hObject);
  struct TextRun *pTextRun = GetTextRun(hObject);
  struct Node2D *pNode2D = GetNode2D(hObject);
  char const *text = pTextRun->Text;
  if (!concept || !concept->_text || !text || !*text) return;
  struct text_info const *info = &pTextRun->_textinfo;
  float left = text_pos(NODE2D_FRAME(pNode2D, Padding, 0), concept->TextHorizontalAlignment,
                        info->txWidth, Node2D_GetFrame(pNode2D, kBox3FieldWidth));
  float top = text_pos(NODE2D_FRAME(pNode2D, Padding, 1), concept->TextVerticalAlignment,
                       info->txHeight, Node2D_GetFrame(pNode2D, kBox3FieldHeight));
  struct vec3 local = Node2D_ToLocalPoint(pNode2D, x, y);
  uint32_t index = TextBlockText_HitTest(concept->_text, local.x - left - info->txInsets.left,
                                         local.y - top - info->txInsets.top);
  int cursor = Input_ByteOffset(text, index);
  Input_Selection(hObject, pInput, extend ? pInput->_anchor : cursor, cursor);
}

HANDLER(Input, Node, LeftButtonDown)
{
  Input_CancelPressTimer(hObject, pInput);
  pInput->_pointerPressed = TRUE;
  pInput->_pressTimer = OBJ_SetTimer(hObject, MAX(1, pInput->HoldInterval));
  axPostMessageW(hObject, ID_Input_ClickStarted, 0, 0);
  Input_EndComposition(hObject, pInput, TRUE);
  Input_PlaceCaret(hObject, pInput, pLeftButtonDown->x, pLeftButtonDown->y, FALSE);
  return FALSE;
}

HANDLER(Input, Object, Detached)
{
  Input_CancelPressTimer(hObject, pInput);
  Input_EndComposition(hObject, pInput, TRUE);
  pInput->_pointerPressed = FALSE;
  return FALSE;
}

HANDLER(Input, Node, LeftButtonDragged)
{
  if (core_GetFocus() != hObject) return FALSE;
  Input_PlaceCaret(hObject, pInput, pLeftButtonDragged->x, pLeftButtonDragged->y, TRUE);
  return TRUE;
}

HANDLER(Input, Node, LeftButtonUp)
{
  Input_CancelPressTimer(hObject, pInput);
  pInput->_pointerPressed = FALSE;
  OBJ_SetFocus(hObject);
  Input_PlaceCaret(hObject, pInput, pLeftButtonUp->x, pLeftButtonUp->y, TRUE);
  if (pInput->Type == kInputTypeCheckbox) {
    bool_t checked = !pInput->Checked;
    PROP_SetValue(OBJ_FindLongProperty(hObject, ID_Input_Checked), &checked);
  }
  return TRUE;
}

HANDLER(Input, Node, MouseEnter)
{
  axPostMessageW(hObject, ID_Input_PointerEntered, 0, 0);
  return FALSE;
}

HANDLER(Input, Node, PointerCanceled)
{
  if (pInput->_pointerPressed) {
    Input_CancelPressTimer(hObject, pInput);
    pInput->_pointerPressed = FALSE;
    axPostMessageW(hObject, ID_Input_ClickCanceled, 0, 0);
  }
  return FALSE;
}

HANDLER(Input, Node, MouseLeave)
{
  axPostMessageW(hObject, ID_Input_PointerLeft, 0, 0);
  return Input_PointerCanceled(hObject, pInput, wParam, NULL);
}

HANDLER(Input, Object, Timer)
{
  if (!pTimer || pTimer->timerId != pInput->_pressTimer || !pInput->_pointerPressed) return FALSE;
  Input_CancelPressTimer(hObject, pInput);
  pInput->_pointerPressed = FALSE;
  axPostMessageW(hObject, ID_Input_LongPress, 0, 0);
  axPostMessageW(hObject, ID_Input_ClickCanceled, 0, 0);
  return TRUE;
}

HANDLER(Input, Object, PropertyChanged)
{
  if (!pPropertyChanged->Property) return FALSE;
  uint32_t id = PROP_GetLongIdentifier(pPropertyChanged->Property);
  // Lua table fields can arrive in either order. The initial text assignment
  // establishes the bounds for an authored caret.
  if (id == ID_Input_Cursor && !GetTextRun(hObject)->Text && !(OBJ_GetFlags(hObject) & OF_STARTED))
    return FALSE;
  if (!pInput->_selecting && (id == ID_TextRun_Text || id == ID_Input_Cursor)) {
    Input_EndComposition(hObject, pInput, TRUE);
    Input_Selection(hObject, pInput, pInput->Cursor, pInput->Cursor);
  }
  if (id == ID_Input_Checked || id == ID_Input_Type) {
    uint32_t flags = OBJ_GetFlags(hObject) & ~OF_CHECKED;
    if ((pInput->Type == kInputTypeCheckbox || pInput->Type == kInputTypeRadio) && pInput->Checked)
      flags |= OF_CHECKED;
    OBJ_SetFlags(hObject, flags);
    OBJ_SetDirty(hObject);
  }
  return FALSE;
}

HANDLER(Input, Object, Create)
{
  OBJ_SetStyle(hObject, OBJ_GetStyle(hObject) | OF_TABSTOP | OF_HOVERABLE);
  return FALSE;
}

HANDLER(Input, Input, Clear)
{
  Input_EndComposition(hObject, pInput, TRUE);
  Input_Replace(hObject, pInput, 0, (int)strlen(Input_Text(hObject)), "", -1, FALSE);
  return TRUE;
}
