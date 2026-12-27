#ifndef PADBIND_H
#define PADBIND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PAD_ACT_COUNT 55
#define PAD_TAB_COUNT 5
#define PAD_TAB_MENUS 3
#define PAD_TAB_OPTIONS 4
#define PAD_OPT_COUNT 1
#define PAD_BTN_COUNT 16
#define PAD_CHORD_ALT 2

enum {
    OPT_PALETTE_CHORDS = 0
};

enum {
    ACT_JUMP = 0,
    ACT_INTERACT,
    ACT_GRAB,
    ACT_HOLD_WEAPON,
    ACT_DASH,
    ACT_AUTO_RUN,
    ACT_SKILL1,
    ACT_SKILL2,
    ACT_SKILL3,
    ACT_SKILL4,
    ACT_CUSTOM1,
    ACT_CUSTOM2,
    ACT_CUSTOM3,
    ACT_CUSTOM4,
    ACT_CUSTOM_EXTRA,
    ACT_CUSTOM_CHANGE,
    ACT_SHAKE,
    ACT_GUARD,
    ACT_ATTRACT,
    ACT_LINKING_THROW,
    ACT_JOB1,
    ACT_JOB2,
    ACT_JOB3,
    ACT_ROLL,
    ACT_THROW_ROPE,
    ACT_ELIXIR,
    ACT_LOCKON,
    ACT_AIM,
    ACT_SHOOT,
    ACT_STANCE,
    ACT_RELOAD,
    ACT_SWITCH_ARROWS,
    ACT_KEEN_SIGHT,
    ACT_CAMRESET,
    ACT_CHAT,
    ACT_MINIMAP,
    ACT_MINIMAP_SCALE,
    ACT_MINIMAP_LOCK,
    ACT_MINIMAP_MARKER,
    ACT_MAP_CURSOR,
    ACT_MULTI,
    ACT_QUICKCHAT,
    ACT_MENU,
    ACT_CONFIRM,
    ACT_CANCEL,
    ACT_UI_X,
    ACT_UI_Y,
    ACT_UI_LB,
    ACT_UI_RB,
    ACT_UI_LT,
    ACT_UI_RT,
    ACT_ITEM_UP,
    ACT_ITEM_DOWN,
    ACT_ITEM_LEFT,
    ACT_ITEM_RIGHT
};

enum {
    BTN_A = 0,
    BTN_B,
    BTN_X,
    BTN_Y,
    BTN_LB,
    BTN_RB,
    BTN_LT,
    BTN_RT,
    BTN_LS,
    BTN_RS,
    BTN_START,
    BTN_BACK,
    BTN_DPAD_UP,
    BTN_DPAD_DOWN,
    BTN_DPAD_LEFT,
    BTN_DPAD_RIGHT
};

#define PAD_CHORD_KEEP 0xFFFFu
#define PAD_CHORD_DEFAULT PAD_CHORD_KEEP

typedef struct PadChord {
    uint16_t buttons; /* bit N is BTN_*. PAD_CHORD_DEFAULT restores the game's shipped binding. */
} PadChord;

typedef struct PadBind {
    PadChord chord[PAD_CHORD_ALT];
} PadBind;

typedef struct PadState {
    uint16_t buttons;
    uint8_t lt;
    uint8_t rt;
    int16_t lx;
    int16_t ly;
    int16_t rx;
    int16_t ry;
} PadState;

/* Vocation ids follow the client's job enum: 1 Fighter .. 11 High Scepter.
 * Profile 0 is the shared binding set every vocation inherits. */
#define PAD_VOC_COUNT 11

typedef struct PadConfig {
    int enabled;
    int trigger_threshold;
    int palette_chords;
    PadBind bind[PAD_ACT_COUNT];
    uint8_t voc_set[PAD_VOC_COUNT][PAD_ACT_COUNT];
    PadBind voc_bind[PAD_VOC_COUNT][PAD_ACT_COUNT];
} PadConfig;

void pad_config_defaults(PadConfig *cfg);
void pad_config_game_layout(PadConfig *cfg);
const char *pad_action_key(int action);
const char *pad_action_label(int action);
const char *pad_action_hint(int action);
int pad_action_from_key(const char *key);
int pad_action_kb(int action);
int pad_action_kb_count(int action);
int pad_action_kb_at(int action, int which);
int pad_action_pad_btn(int action);
int pad_action_pad_slot_count(int action);
int pad_action_pad_slot_at(int action, int which);
int pad_action_tab(int action);
int pad_tab_count(void);
const char *pad_tab_label(int tab);
int pad_tab_action_count(int tab);
int pad_tab_action(int tab, int row);
int pad_tab_row(int action);
const char *pad_option_key(int option);
const char *pad_option_label(int option);
const char *pad_option_hint(int option);
int pad_option_default(int option);
int pad_option_get(const PadConfig *cfg, int option);
void pad_option_set(PadConfig *cfg, int option, int value);
int pad_palette_action(int action);
uint16_t pad_palette_buttons(const PadConfig *cfg, int palette_action);
int pad_effective_bind(const PadConfig *cfg, int action, uint16_t default_face, PadBind *out);
void pad_effective_format(const PadConfig *cfg, int action, char *out, int out_size);
/* For each HUD guide button, the field action bound to the held modifiers
 * plus that button, or -1. With held 0 it names single-button binds, falling
 * back to defaults (the game's shipped binds, chord 0 empty when unknown);
 * otherwise only binds this addon sets count. Returns how many guides name an
 * action. */
int pad_guide_actions(const PadConfig *cfg, const PadBind *defaults, uint16_t held, const int *buttons, int count,
                      int *out);
/* For each HUD guide button other than the triggers, an action bound to that
 * button alone which the client's own guides never name, or -1 to keep the
 * client's text. A button that also holds an action the client names, other
 * than a palette, Interact, or Grab, keeps its text. */
void pad_guide_singles(const PadConfig *cfg, const PadBind *defaults, const int *buttons, int count, int *out);
/* The action whose icon the client draws beside a trigger: the one shipped
 * on that trigger, multi shortcut or simple communication. */
int pad_guide_icon_action(const PadBind *defaults, int button);
/* Whether an action, on its shipped bind when left on Default, sits on that
 * button alone. */
int pad_guide_on_button(const PadConfig *cfg, const PadBind *defaults, int action, int button);
const char *pad_button_key(int button);
const char *pad_button_label(int button);
int pad_button_from_key(const char *key);
int pad_button_is_modifier(int button);
uint16_t pad_modifier_bits(void);
uint16_t pad_button_bit(int button);
uint16_t pad_xinput_mask(int button);

int pad_chord_is_keep(PadChord chord);
int pad_chord_parse(const char *text, PadChord *chord);
void pad_chord_format(PadChord chord, char *out, int out_size);
int pad_bind_parse(const char *text, PadBind *bind);
void pad_bind_format(const PadBind *bind, char *out, int out_size);
int pad_chord_down(PadChord chord, const PadState *state, int trigger_threshold);
int pad_bind_down(const PadBind *bind, const PadState *state, int trigger_threshold);
uint16_t pad_state_bits(const PadState *state, int trigger_threshold);

int pad_action_fallback(int action, PadBind *out);

const char *pad_voc_name(int voc);
const char *pad_voc_key(int voc);
const char *pad_voc_abbrev(int voc);
int pad_voc_from_key(const char *key);
/* Label the vocation gives a job-tab action, or NULL when it has no use for it. */
const char *pad_voc_action_label(int voc, int action);
/* Fills actions with the job-tab rows for a vocation; voc 0 lists them all. */
int pad_voc_job_actions(int voc, int *actions, int max);
/* Game-style label naming every vocation that uses a job-tab action. With
 * tagged set, vocation abbreviations carry the client's COL colour tags. */
void pad_voc_combined_label(int action, int tagged, char *out, int out_size);
const PadBind *pad_profile_bind(const PadConfig *cfg, int voc, int action);
int pad_profile_overrides(const PadConfig *cfg, int voc, int action);
void pad_profile_set(PadConfig *cfg, int voc, int action, const PadBind *bind);
void pad_profile_clear(PadConfig *cfg, int voc, int action);
/* Copies cfg with the vocation's overrides folded into bind[]. */
void pad_config_for_vocation(const PadConfig *cfg, int voc, PadConfig *out);

#ifdef __cplusplus
}
#endif

#endif
