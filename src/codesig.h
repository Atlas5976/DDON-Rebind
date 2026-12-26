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

/* uGUIOption setup tail: loads the option message file into the slot right
 * after the row table, then returns whether it loaded. Several GUI classes
 * share this shape, so the pushed path picks the option window. */
#define SIG_OPTION_LOAD "68 81 00 00 00 8D 86 ?? ?? 00 00 68 ?? ?? ?? ?? 50 E8 ?? ?? ?? ?? 83 C4 0C 84 C0 0F 95 C0 5E C3"
#define SIG_OPTION_LOAD_MESSAGE_SLOT 7
#define SIG_OPTION_LOAD_PATH 12
#define SIG_OPTION_LOAD_HOOK 22
#define SIG_OPTION_LOAD_HOOK_LEN 5
#define OPTION_MESSAGE_PATH "ui\\option_res_win"

/* Option row button caption: rows mapped to option 0xC or 0xD get a
 * dedicated caption message, everything else keeps its data id in ebx. */
#define SIG_OPTION_LABEL "E8 ?? ?? ?? ?? 83 E8 0C 74 0A 48 75 0C BB ?? ?? 00 00 EB 05 BB ?? ?? 00 00 8B 0D"
#define SIG_OPTION_LABEL_HOOK 5
#define SIG_OPTION_LABEL_HOOK_LEN 20
#define SIG_OPTION_LABEL_OTHER 14
#define SIG_OPTION_LABEL_CUSTOMIZE 21

/* Option row button press: dispatches Calibration (0xD6), Key Config (0x156)
 * and the vocation switch (0x158) by the pressed row's data id. */
#define SIG_OPTION_PRESS "8B 44 24 ?? 8B 00 2D D6 00 00 00 0F 84 ?? ?? ?? ?? 2D 80 00 00 00 74 ?? 83 E8 02 0F 85 ?? ?? ?? ??"
#define SIG_OPTION_PRESS_SLOT_DISP 3
#define SIG_OPTION_PRESS_HOOK 24
#define SIG_OPTION_PRESS_HOOK_LEN 9
#define SIG_OPTION_PRESS_SKIP_REL 29

/* GUI message lookup (sGUI, message file, index) after Revival redirected its
 * first seven bytes to its own lookup. */
#define SIG_GUI_MESSAGE "E9 ?? ?? ?? ?? 90 90 75 08 B8 ?? ?? ?? ?? C2 08 00 56 8B 74 24 08 85 F6"
#define SIG_GUI_MESSAGE_HOOK_LEN 5

long code_find(const uint8_t *data, size_t size, const char *pattern, size_t start);
int code_find_unique(const uint8_t *data, size_t size, const char *pattern, size_t *offset);

#ifdef __cplusplus
}
#endif

#endif
