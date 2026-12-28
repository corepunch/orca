#include <include/orca_input.h>
#ifdef __ANDROID__
#include <libs/platform/android/ax_android.h>
#endif

void
ORCA_PostIME(enum OrcaIMEOperation op, char const *text, int cursor)
{
  size_t size = text ? strlen(text) + 1 : 0;
  struct OrcaIMEEvent *ime = malloc(sizeof(*ime) + size);
  if (!ime) return;
  ime->cursor = cursor;
  ime->hasText = text != NULL;
  if (text) memcpy(ime->text, text, size);
  struct AXmessage message = { .message = ORCA_EVENT_IME, .wParam = op, .lParam = ime };
  if (!axOwnMessageData(&message, ime, free)) return;
#ifdef __ANDROID__
  axAndroidPostMessage(message);
#else
  axPostMessageOwnedW(message);
#endif
}
