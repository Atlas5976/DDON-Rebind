#ifndef CODESIG_H
#define CODESIG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* uGUIActionPalette per-frame guide update: the branch that shows the multi
 * shortcut and simple communication icons unless a palette is held. */
#define SIG_TRIGGER_ICONS "A1 ?? ?? ?? ?? 8B 8F 20 0A 00 00 80 B8 ?? ?? 00 00 00 74 1E 85 C9 74 07 6A 00 E8"
#define SIG_TRIGGER_ICONS_BRANCH 18
#define TRIGGER_ICONS_SHOW 0x74u
#define TRIGGER_ICONS_HIDE 0xEBu

/* Loads of the sPadExt singleton followed by its cPadInfo member. */
#define SIG_PAD_EXT "8B 0D ?? ?? ?? ?? 8D 89 78 10 00 00 E8"
#define SIG_PAD_EXT_GLOBAL 2
#define PAD_INFO_OFFSET 0x1078u

/* cPadInfo::getPadSetting, which fixes the setting array offset and length. */
#define SIG_PAD_GET_SETTING "8B 44 24 04 83 F8 39 7C 05 33 C0 C2 04 00 8B 84 81 18 02 00 00 C2 04 00"
#define PAD_SETTING_OFFSET 0x218u

long code_find(const uint8_t *data, size_t size, const char *pattern, size_t start);
int code_find_unique(const uint8_t *data, size_t size, const char *pattern, size_t *offset);

#ifdef __cplusplus
}
#endif

#endif
