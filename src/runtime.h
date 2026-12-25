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
int pad_runtime_apply_keystroke(XINPUT_KEYSTROKE *keystroke);
int pad_runtime_bind_action(int action, PadChord chord);
int pad_runtime_job(void);
int pad_runtime_profiles_enabled(void);
int pad_runtime_set_profiles_enabled(int enabled);
int pad_runtime_job_profile_exists(int job);
int pad_runtime_create_job_profile(int job);
int pad_runtime_delete_job_profile(int job);
void pad_runtime_log(const char *text);

#endif
