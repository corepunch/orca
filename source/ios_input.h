#ifndef ORCA_IOS_INPUT_H
#define ORCA_IOS_INPUT_H

#include <include/orca.h>

struct Input;

// Keep UIKit's input-method proxy synchronized with the engine focus. Calls
// and delegate callbacks run on the iOS main thread.
void ORCA_IOS_Input_Update(struct Object *focus, struct Input *input,
                           int keyboardType, bool_t secure);
void ORCA_IOS_Input_Clear(void);

#endif
