#ifndef PADBIND_BUTTONCONFIG_H
#define PADBIND_BUTTONCONFIG_H

#include <stdint.h>

/* Runs the client's Key Config window on controller bindings: our category,
 * key list and event handler objects replace cMenuKeyConfig's while the
 * window is opened through Button Config. */
void buttonconfig_install(void (*log)(const char *line));
/* Marks the next Key Config window as Button Config. Returns 0 when the
 * window hooks are not in place. */
int buttonconfig_begin(void);
void buttonconfig_end(void);
/* Replacement text for the Key Config message file, or NULL. */
const char *buttonconfig_message(uint32_t gmd, uint32_t index);

#endif
