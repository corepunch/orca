#include <include/orca_input.h>
#ifdef __ANDROID__
#include <libs/platform/android/ax_android.h>
#endif

static void
PostInputMethod(enum OrcaIMEOperation op, struct OrcaIMEEvent *ime)
{
  struct AXmessage message = { .message = ORCA_EVENT_IME, .wParam = op, .lParam = ime };
  if (!axOwnMessageData(&message, ime, free)) return;
#ifdef __ANDROID__
  axAndroidPostMessage(message);
#else
  axPostMessageOwnedW(message);
#endif
}

void
ORCA_PostIME(enum OrcaIMEOperation op, char const *text, int cursor)
{
  size_t size = text ? strlen(text) + 1 : 0;
  struct OrcaIMEEvent *ime = calloc(1, sizeof(*ime) + size);
  if (!ime) return;
  ime->cursor = cursor;
  ime->hasText = text != NULL;
  if (text) memcpy(ime->text, text, size);
  PostInputMethod(op, ime);
}

void
ORCA_PostIMEDelete(int before, int after, bool_t codePoints)
{
  struct OrcaIMEEvent *ime = calloc(1, sizeof(*ime));
  if (!ime) return;
  ime->before = before;
  ime->after = after;
  ime->codePoints = codePoints;
  PostInputMethod(ORCA_IME_DELETE, ime);
}
