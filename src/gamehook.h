#ifndef GAMEHOOK_H
#define GAMEHOOK_H

#include "padbind.h"

void gamehook_start(const char *log_path);
void gamehook_stop(void);
void gamehook_set_config(const PadConfig *cfg);
void gamehook_tick(void);

#endif
