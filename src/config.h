#ifndef PADBIND_CONFIG_H
#define PADBIND_CONFIG_H

#include "padbind.h"

#ifdef __cplusplus
extern "C" {
#endif

int pad_config_load(const char *path, PadConfig *cfg);
int pad_config_save(const char *path, const PadConfig *cfg);

#ifdef __cplusplus
}
#endif

#endif
