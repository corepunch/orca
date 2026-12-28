#pragma once

#include <include/orca.h>

#define ORCA_EVENT_IME 0x686255au  /* InputMethod */

enum OrcaIMEOperation {
  ORCA_IME_UPDATE,
  ORCA_IME_COMMIT,
  ORCA_IME_CANCEL,
  ORCA_IME_DELETE,
};

struct OrcaIMEEvent {
  int cursor;
  int before;
  int after;
  bool_t codePoints;
  bool_t hasText;
  char text[];
};

/* The queue takes a UTF-8 snapshot. A NULL commit accepts the marked text. */
ORCA_API void ORCA_PostIME(enum OrcaIMEOperation op, char const *text, int cursor);
ORCA_API void ORCA_PostIMEDelete(int before, int after, bool_t codePoints);
