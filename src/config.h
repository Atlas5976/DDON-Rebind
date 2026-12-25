#ifndef PADBIND_CONFIG_H
#define PADBIND_CONFIG_H

#include "padbind.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PadProfiles {
    int profiles_enabled;
    PadConfig shared;
    int have_job[PAD_JOB_COUNT + 1];
    PadConfig job[PAD_JOB_COUNT + 1];
} PadProfiles;

int pad_config_load(const char *path, PadConfig *cfg);
int pad_config_save(const char *path, const PadConfig *cfg);
void pad_profiles_defaults(PadProfiles *profiles);
int pad_profiles_load(const char *path, PadProfiles *profiles);
int pad_profiles_save(const char *path, const PadProfiles *profiles);
void pad_profiles_select(const PadProfiles *profiles, int job, PadConfig *cfg);

#ifdef __cplusplus
}
#endif

#endif
