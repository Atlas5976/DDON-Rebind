#ifndef INPUTHOOK_H
#define INPUTHOOK_H

#include <stdint.h>

void inputhook_poll(void);
int inputhook_ready(void);
/* Reports whether the player whose pad state the client's pad update is
 * reading keys for aims Ruin Blade; set by the full edition. */
void inputhook_set_ruin_blade_check(int (*aiming)(uint32_t pad_state));

#endif
