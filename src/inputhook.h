#ifndef INPUTHOOK_H
#define INPUTHOOK_H

void inputhook_poll(void);
int inputhook_ready(void);
/* Reports whether High Scepter is aiming Ruin Blade; set by the full edition. */
void inputhook_set_ruin_blade_check(int (*aiming)(void));

#endif
