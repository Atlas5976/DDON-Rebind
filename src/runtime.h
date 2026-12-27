#ifndef PADBIND_RUNTIME_H
#define PADBIND_RUNTIME_H

#include <windows.h>
#include <xinput.h>

#include "padbind.h"

void pad_runtime_init(HMODULE module);
void pad_runtime_reload(void);
const PadConfig *pad_runtime_config(void);
void pad_runtime_apply_state(XINPUT_STATE *state);
int pad_runtime_game_pad(PadState *now, PadState *before, int *threshold);
int pad_runtime_pad_state(PadState *now, PadState *before);
int pad_runtime_apply_keystroke(XINPUT_KEYSTROKE *keystroke);
int pad_runtime_bind_action(int action, PadChord chord);
int pad_runtime_set_option(int option, int value);
void pad_runtime_log(const char *text);
int pad_runtime_copy_config(PadConfig *out);
/* Runs edit on a copy of the stored config, then saves and applies it when
 * edit returns nonzero. */
int pad_runtime_edit(int (*edit)(PadConfig *cfg, void *ctx), void *ctx);
int pad_runtime_job(void);
void pad_runtime_set_job(int job);
/* Whether the HUD showed an Interact prompt (examine, speak, sit, ...) on
 * its last frame; reads as no prompt once the HUD stops updating. */
void pad_runtime_set_prompt(int up);
int pad_runtime_prompt_up(void);
/* hook runs on each controller poll the game makes, on the game's thread. */
void pad_runtime_set_poll_hook(void (*hook)(void));

#endif
