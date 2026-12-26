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
int gamehook_touch_original(KeyEntrySnap *snap);
int gamehook_copy_chords(ChordTable *chords);

#endif
