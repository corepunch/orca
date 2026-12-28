#pragma once

#include <include/orca.h>

#define ORCA_EVENT_IME 0x686255au  /* InputMethod */

enum OrcaIMEOperation {
  ORCA_IME_UPDATE,
  ORCA_IME_COMMIT,
  ORCA_IME_CANCEL,
};

struct OrcaIMEEvent {
  int cursor;
  bool_t hasText;
  char text[];
};

/* The queue takes a UTF-8 snapshot. A NULL commit accepts the marked text. */
ORCA_API void ORCA_PostIME(enum OrcaIMEOperation op, char const *text, int cursor);
