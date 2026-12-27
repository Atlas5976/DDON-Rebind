#ifndef INPUTHOOK_H
#define INPUTHOOK_H

#include <stdint.h>

void inputhook_poll(void);
int inputhook_ready(void);
/* Reports the player's current action while High Scepter, or -1, from the pad
 * state the client's pad update read the key for; set by the full edition. */
void inputhook_set_ruin_blade_check(int32_t (*action)(uint32_t pad_state));

#endif
