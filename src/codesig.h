#ifndef CODESIG_H
#define CODESIG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* uGUIActionPalette per-frame guide update: unless an option byte is set, it
 * shows the multi shortcut and simple communication icons, which belong to the
 * LT and RT guides, and blanks those guides' text. Gives the icon fields and
 * the GUI object's thiscall setVisible(bool). */
#define SIG_TRIGGER_ICONS                                                                                          \
    "A1 ?? ?? ?? ?? 8B 8F ?? ?? 00 00 80 B8 ?? ?? 00 00 00 74 1E 85 C9 74 07 6A 00 E8 ?? ?? ?? ?? 8B 8F ?? ?? 00 " \
    "00 85 C9"
#define SIG_TRIGGER_ICONS_LT 7
#define SIG_TRIGGER_ICONS_SET_VISIBLE 27
#define SIG_TRIGGER_ICONS_RT 33

/* uGUIActionPalette filing an Interact prompt (examine, speak, rescue,
 * revive, sit, stand, bath, put) under the touch pad slot 0x20; reached only
 * while one is up. The hook copies the two pushes it replaces. */
#define SIG_TOUCH_PROMPT "6A 01 FF B4 9F 00 20 00 00 8B CF 6A 20 E8"
#define SIG_TOUCH_PROMPT_HOOK_LEN 9

/* uGUIActionPalette writing High Scepter's stance text straight into the LB
 * guide (+0x94c) instead of filing it under the stance's pad slot. */
#define SIG_STANCE_GUIDE "8B 85 7C 26 00 00 85 C0 74 16 80 78 6F 00 74 10 6A 06 53 8B CF E8 ?? ?? ?? ?? 89 87 4C 09 00 00"
#define SIG_STANCE_GUIDE_HOOK 26
#define SIG_STANCE_GUIDE_HOOK_LEN 6
#define HUD_GUIDE_LB 4

/* The field shortcut update's controller path asks cGUIUtility::IsDirectChat
 * before it checks the menu shortcuts, and returns without checking them when
 * the Direct Chat option is on. Gives that call and the shortcut check after it. */
#define SIG_MENU_SHORTCUT_GATE "E8 ?? ?? ?? ?? 84 C0 0F 85 ?? ?? ?? ?? 8B CE E8 ?? ?? ?? ?? 5F C6 46 04 00"
#define SIG_MENU_SHORTCUT_GATE_CALL 1
#define SIG_MENU_SHORTCUT_GATE_LEN 5

/* uGUIActionPalette asking the player whether a custom skill palette is held
 * (thiscall, returns al); while it is, the client blanks every guide but the
 * palettes' own. */
#define SIG_PALETTE_MODE "8B CD E8 ?? ?? ?? ?? 84 C0 74 39 33 C9 8B C1 83 E8 04"
#define SIG_PALETTE_MODE_CALL 3

/* cPlayer's custom skill for a held palette (0x100c040). The palette object
 * sits at player+[PALETTE], its active palette (0 main, 1 sub) at
 * +[ACTIVE], and each SLOTS field holds a two-entry skill id array indexed
 * by that palette, for custom skills 1 to 4 in order. */
#define SIG_CUSTOM_SKILL                                                                                           \
    "8B 44 24 04 56 8B F1 83 F8 03 0F 87 ?? ?? ?? ?? FF 24 85 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 40 40 83 E0 04 83 C8 " \
    "00 0F 84 ?? ?? ?? ?? 8B 44 24 0C C7 00 1C 00 00 00 8B 8E"
#define SIG_CUSTOM_SKILL_PALETTE 0x37
#define SIG_CUSTOM_SKILL_ACTIVE 0x45
#define SIG_CUSTOM_SKILL_SLOTS {0xEC, 0x12B, 0x5E, 0xAD}

/* uGUIActionPalette naming a custom skill: the GUI manager global, then a
 * call to its thiscall getCustomSkillName(job, skill id), which returns the
 * client's message text. */
#define SIG_SKILL_NAME "8B 0D ?? ?? ?? ?? 6A 01 50 6A 03 E8 ?? ?? ?? ?? 50 FF 74 24 1C 8B CF E8"
#define SIG_SKILL_NAME_MANAGER 2
#define SIG_SKILL_NAME_CALL 12

/* uGUIActionPalette right before it draws its button guides: mov ecx, ebp;
 * call. edi is the HUD and ebp the player; its guide text pointers sit at HUD_GUIDE_TEXT in the
 * order of HUD_GUIDE_MASKS, the pad masks its guide setter files them by. */
#define SIG_HUD_GUIDES "8B CD E8 ?? ?? ?? ?? 68 07 10 00 00 8B C8 E8 ?? ?? ?? ?? 8A C8 88 4C 24 12"
#define SIG_HUD_GUIDES_HOOK_LEN 7
#define SIG_HUD_GUIDES_CALL 3
#define HUD_GUIDE_TEXT 0x93Cu
#define HUD_GUIDE_COUNT 9
#define HUD_GUIDE_MASKS {0x1000u, 0x4000u, 0x8000u, 0x2000u, 0x0100u, 0x0200u, 0x0400u, 0x0800u, 0x0004u}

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

/* The option press dispatcher's Key Config branch (row 0x156) loads the menu
 * system singleton before opening cMenuKeyConfig. */
#define SIG_OPTION_PRESS_KEY_CONFIG_REL 23
#define SIG_KEY_CONFIG_OPEN "8B 0D ?? ?? ?? ?? 8D 86 ?? ?? ?? ?? 50 8D 89 ?? ?? ?? ?? E8"
#define SIG_KEY_CONFIG_OPEN_HOOK_LEN 6

/* cMenuKeyConfig::showGUI(uGUIKeyConfig&): hands the window its category
 * list, key list and event handler, then shows it. */
#define SIG_KC_SHOW                                                                                                \
    "83 EC 24 53 55 8B 6C 24 30 56 8B F1 8B CD 89 74 24 0C 32 DB E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 8B 86 80 00 " \
    "00 00 89 44 24 18 57 8D 44 24 14 8D 9E 84 00 00 00 50 8B CD C7 44 24 18 ?? ?? ?? ?? 89 5C 24 1C E8 ?? ?? ?? ?? " \
    "8B CD E8 ?? ?? ?? ?? 8B CD 8B F8 E8 ?? ?? ?? ?? 8B CD 8B F0 E8 ?? ?? ?? ?? 89 44 24 28 8D 44 24 20 50 8B CD C7 " \
    "44 24 24 ?? ?? ?? ?? 89 5C 24 28 89 74 24 30 89 7C 24 34 E8 ?? ?? ?? ?? 8B 44 24 10 83 C0 7C 50 8B CD E8 ?? ?? " \
    "?? ?? 8B CD E8"
#define SIG_KC_SHOW_HOOK_LEN 5
#define SIG_KC_SHOW_IS_SHOWABLE 0x15
#define SIG_KC_SHOW_SET_CATEGORIES 0x46
#define SIG_KC_SHOW_SET_KEYS 0x83
#define SIG_KC_SHOW_SET_HANDLER 0x92
#define SIG_KC_SHOW_SHOW 0x99
#define KC_MENU_HANDLER 0x7Cu

/* uGUIKeyConfig input mode update: waits for the key to assign. The cancel
 * path names setMode and the key list's setKey. */
#define SIG_KC_MOVE_INPUT                                                                                          \
    "83 EC 24 53 56 57 8B F9 8B 0D ?? ?? ?? ?? 8B 81 ?? ?? 00 00 C1 E0 0A 8B B4 08 ?? ?? 00 00 8B 01 FF 50 30 85 C6 " \
    "74 ?? 6A 03 8B CF E8 ?? ?? ?? ?? 8B 8F 90 24 00 00 66 8B 97 C0 25 00 00 66 8B B7 C2 25 00 00 85 C9 74 ?? 8B 89 " \
    "A8 06 00 00 51 8B C4 51 66 89 10 8D 8F 70 23 00 00 66 89 70 02 E8"
#define SIG_KC_MOVE_INPUT_HOOK_LEN 5
#define SIG_KC_MOVE_INPUT_SET_MODE 0x2C
#define SIG_KC_MOVE_INPUT_SET_KEY 0x60

/* Input mode's undo record push: slot 0x259 + category (0 past three). */
#define SIG_KC_UNDO_PUSH                                                                                           \
    "83 FB 03 1B C0 23 C3 8D 88 59 02 00 00 8B 44 24 20 C1 E1 04 03 CF 51 8B D4 66 89 02 66 8B 87 C2 25 00 00 66 89 " \
    "42 02 E8"
#define SIG_KC_UNDO_PUSH_CALL 0x28

/* uGUIKeyConfig::cKeySettingItem::setKey(Key): formats the key column. */
#define SIG_KC_ROW_KEY "83 EC 44 8B 44 24 48 56 8B F1 C6 44 24 08 00 C7 44 24 04 00 00 00 00 66 85 C0 74"
#define SIG_KC_ROW_KEY_HOOK_LEN 7
#define SIG_KC_ROW_TEXT "8B 4E 48 85 C9 74 ?? 8D 54 24 08 8D 72 01 8D 49 00 8A 02 42 84 C0 75 F9 2B D6 52 8D 44 24 0C 50 E8"
#define SIG_KC_ROW_TEXT_CALL 0x21
#define KC_ROW_MESSAGE 0x48u

/* uGUIKeyConfig::setDefaultTexts fills the sort pulldown from a message id
 * table, then sets how many entries it shows. */
#define SIG_KC_SORT_FILL                                                                                           \
    "33 F6 8D A4 24 00 00 00 00 FF B6 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? FF B7 ?? ?? 00 00 E8 ?? ?? ?? ?? 6A 01 50 8D 8F " \
    "?? ?? 00 00 E8 ?? ?? ?? ?? 83 C6 04 83 FE ?? 72 ?? 6A ?? 8D 8F ?? ?? 00 00 E8 ?? ?? ?? ?? 5F 5E 5D 5B 83 C4 1C C3"
#define SIG_KC_SORT_FILL_HOOK_LEN 9
#define SIG_KC_SORT_FILL_PULLDOWN 37
#define SIG_KC_SORT_FILL_ADD 42
#define SIG_KC_SORT_FILL_VISIBLE 63
#define SIG_KC_SORT_FILL_DONE 67

/* uGUIKeyConfig::setKeyListKeysAndStates(const cKeyListItems&). */
#define SIG_KC_REFRESH_KEYS "83 EC 10 53 55 56 57 8B F9 80 BF 9F 03 00 00 00 0F 84"

/* sInputManager::setJobId(JOB_ENUM). The byte before the real entry is
 * filler the epilogue never pops. */
#define SIG_SET_JOB "55 81 EC 04 01 00 00 56 57 8B BC 24 10 01 00 00 8B F1 8D 47 FF 83 F8 0A 0F 87"
#define SIG_SET_JOB_HOOK 1
#define SIG_SET_JOB_HOOK_LEN 6

/* uGUIOption hands the player's job to setJobId when it applies settings:
 * the player manager global, its player getter (thiscall), the player's
 * ready flag at +0x10 bit 0, and the job getter (cdecl, player argument). */
#define SIG_PLAYER_JOB                                                                                             \
    "8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 5E 5B 85 C0 74 1E F6 40 10 01 74 18 50 E8 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 0F B6 C0 " \
    "83 C4 04 50 E8"
#define SIG_PLAYER_JOB_MANAGER 2
#define SIG_PLAYER_JOB_PLAYER 7
#define SIG_PLAYER_JOB_GET 25
#define SIG_PLAYER_JOB_INPUT 31
#define PLAYER_READY_FLAGS 0x10u

/* The live pad update keeps its pad state in esi for every key read; the
 * state holds the player's human at +0x28, and the human points at its job
 * byte in the player data at the captured offset. */
#define SIG_PAD_HUMAN "8B 46 28 BF FF 00 00 00 F6 80 ?? ?? ?? ?? 10 74 ?? 8B 88 ?? ?? ?? ?? 85 C9 74 ?? E8"
#define SIG_PAD_HUMAN_JOB 19
#define PAD_STATE_HUMAN 0x28u

/* The job getter opens with mov ecx,[esp+4]; test ecx,ecx; jz; add ecx,imm32,
 * the job byte's offset in the player data. */
#define JOB_GET_OPENING "8B 4C 24 04 85 C9 74 ?? 81 C1"
#define JOB_GET_OFFSET 10

/* A High Scepter action checking whether its owner (at +0x24) runs action
 * 0x2021, Ruin Blade's aim, through the human's current-action getter
 * (thiscall, returns the action id or -1). */
#define SIG_PLAYER_ACTION "8B 4E 24 E8 ?? ?? ?? ?? 3D 21 20 00 00 75"
#define SIG_PLAYER_ACTION_CALL 4
#define ACTION_RUIN_BLADE_AIM 0x2021
#define JOB_HIGH_SCEPTER 11

/* sInputManager keeps four key sets of 28 bytes from +0x68; gameplay reads
 * the key object pointers of set [+0x64] (or set 3) at +0x80 + 28 * set. */
#define INPUT_KEY_SETS 4
#define INPUT_KEY_SET_ARRAY 0x80u
#define INPUT_KEY_SET_STRIDE 28u

/* GUI message lookup by key; its call names rGUIMessage::getIndex. */
#define SIG_MESSAGE_BY_KEY "56 8B 74 24 08 85 F6 75 09 B8 ?? ?? ?? ?? 5E C2 08 00 FF 74 24 0C 8B CE E8"
#define SIG_MESSAGE_BY_KEY_INDEX 0x19

/* Scroll list: lets go of every display slot so none still points at a row.
 * setKeyListItems refreshes the slots before it lays them out again, so a
 * list that loses rows must release them first. */
#define SIG_LIST_RELEASE_SLOTS                                                                                     \
    "56 8B F1 33 C9 39 8E CC 00 00 00 76 ?? 8D 49 00 8B 86 D8 00 00 00 8B 04 88 85 C0 74 ?? C7 40 04 00 00 00 00 " \
    "66 C7 40 19 00 00"
#define KC_KEY_SCROLL 0x2380u

/* cMenuKeyConfig::onKeyListSubMenu opens the row pop-up (Set to blank keys,
 * Revert, Restore Default Settings) and moves the menu to its pop-up state. */
#define SIG_KC_SUB_MENU                                                                                            \
    "8B 35 ?? ?? ?? ?? 81 C6 ?? ?? ?? ?? 8B CE E8 ?? ?? ?? ?? 55 8B CE C7 46 04 00 00 00 00 E8 ?? ?? ?? ?? 8A 44 " \
    "24 13 88 46 7C 8B 44 24 14 88 5E 7D C7 86 80 00 00 00 FF FF FF FF 6A 01 8B CD C7 40 88 09 00 00 00 E8"
#define SIG_KC_SUB_MENU_GLOBAL 2
#define SIG_KC_SUB_MENU_POPUP 8
#define SIG_KC_SUB_MENU_RESET 15
#define SIG_KC_SUB_MENU_OPEN 30
#define SIG_KC_SUB_MENU_STATE_DISP 64
#define SIG_KC_SUB_MENU_STATE 65
#define SIG_KC_SUB_MENU_LOCK 70
#define KC_POPUP_STATE 0x04u
#define KC_POPUP_KEY_ROW 0x7Cu
#define KC_POPUP_CAN_BLANK 0x7Du
#define KC_POPUP_CHOICE 0x80u

/* The menu's pop-up state once a row command is chosen: applies it to the
 * client's own key data. */
#define SIG_KC_SUB_MENU_DONE                                                                                       \
    "8B 0D ?? ?? ?? ?? 8D 89 ?? ?? ?? ?? E8 ?? ?? ?? ?? 85 C0 0F 84 ?? ?? ?? ?? C7 43 04 02 00 00 00 83 F8 01 0F " \
    "85 ?? ?? ?? ?? 8B CD E8 ?? ?? ?? ?? 8B CD 89 44 24 10 E8"
#define SIG_KC_SUB_MENU_DONE_HOOK 41
#define SIG_KC_SUB_MENU_DONE_HOOK_LEN 7
#define SIG_KC_SUB_MENU_DONE_CALL 44
#define SIG_KC_SUB_MENU_DONE_EXIT 267
#define SIG_KC_SUB_MENU_DONE_EXIT_BYTES "33 C0 5F 5E 5D 5B 83 C4 20 C3"

/* State 2 of cMenuKeyConfig::update, run every frame while the window is
 * open and idle: push ebp (window); mov ecx, ebx (menu); call. */
#define SIG_KC_IDLE "55 8B CB E8 ?? ?? ?? ?? 33 C0 5F 5E 5D 5B 83 C4 20 C3 55 8B CB E8"
#define SIG_KC_IDLE_HOOK_LEN 8
#define SIG_KC_IDLE_CALL 4

/* cMenuKeyConfig's close check: each key set the client rejects shows a
 * warning (message 0x1EF) and waits in state 7; otherwise the menu enters
 * state 3, which tears the window down on its next update. */
#define SIG_KC_CLOSE_CHECK                                                                                         \
    "53 56 57 8B D9 33 F6 EB ?? 8D A4 24 00 00 00 00 56 8D 8B 84 00 00 00 E8 ?? ?? ?? ?? 84 C0 75 ?? 6A 01 56 8D " \
    "8B 84 00 00 00 E8 ?? ?? ?? ?? 84 C0 75 ?? 46 83 FE 03 72 ?? 5F 5E C7 43 04 03 00 00 00"
#define KC_MENU_STATE 0x04u
#define KC_MENU_CLOSING 3u
#define KC_WINDOW_MODE 0x7F0u
#define KC_MODE_INPUT 2u
#define KC_PULLDOWN_OPEN 0x111Cu

long code_find(const uint8_t *data, size_t size, const char *pattern, size_t start);
int code_find_unique(const uint8_t *data, size_t size, const char *pattern, size_t *offset);

#ifdef __cplusplus
}
#endif

#endif
