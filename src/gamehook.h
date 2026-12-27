#ifndef GAMEHOOK_H
#define GAMEHOOK_H

#include "inputsplit.h"
#include "keytable.h"

void gamehook_start(const char *log_path);
void gamehook_stop(void);
void gamehook_set_config(const PadConfig *cfg);
void gamehook_tick(void);
int gamehook_copy_config(PadConfig *cfg);
int gamehook_copy_masks(KeyMasks *masks);
/* Whether the trigger icons are hidden, leaving their guide slots to text. */
int gamehook_trigger_icons_hidden(void);
int gamehook_touch_original(KeyEntrySnap *snap);
int gamehook_copy_chords(ChordTable *chords);
/* The controller binding the client shipped for an action, before ours. */
int gamehook_default_bind(int action, PadBind *out);
/* Searches the game's executable sections and returns how many matches the
 * optional accept callback kept; first receives the first kept match. */
/* root is the address of the client's input manager global; its key sets
 * replace the memory scan as the action tables. */
void gamehook_follow_input_manager(uint32_t root);
int gamehook_find_code(const char *pattern, int (*accept)(uintptr_t hit, void *ctx), void *ctx, uintptr_t *first);

#endif
