#ifndef PADBIND_H
#define PADBIND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PAD_ACT_COUNT 33
#define PAD_BTN_COUNT 16
#define PAD_CHORD_ALT 2

enum {
    ACT_JUMP = 0,
    ACT_INTERACT,
    ACT_CONFIRM,
    ACT_CANCEL,
    ACT_GRAB,
    ACT_LIGHT,
    ACT_HEAVY,
    ACT_SKILL1,
    ACT_SKILL2,
    ACT_SKILL3,
    ACT_SKILL4,
    ACT_CUSTOM1,
    ACT_CUSTOM2,
    ACT_CUSTOM3,
    ACT_CUSTOM4,
    ACT_CUSTOM_CHANGE,
    ACT_GUARD,
    ACT_DASH,
    ACT_CAMRESET,
    ACT_LOCKON,
    ACT_SHOOT,
    ACT_AVOID,
    ACT_ROLL,
    ACT_MENU,
    ACT_CHAT,
    ACT_MULTI,
    ACT_QUICKCHAT,
    ACT_DPAD_UP,
    ACT_DPAD_DOWN,
    ACT_DPAD_LEFT,
    ACT_DPAD_RIGHT,
    ACT_MAIN_WEAPON,
    ACT_SUB_WEAPON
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

typedef struct PadConfig {
    int enabled;
    int trigger_threshold;
    PadBind bind[PAD_ACT_COUNT];
} PadConfig;

void pad_config_defaults(PadConfig *cfg);
void pad_config_game_layout(PadConfig *cfg);
const char *pad_action_key(int action);
const char *pad_action_label(int action);
int pad_action_from_key(const char *key);
int pad_action_kb(int action);
int pad_action_pad_btn(int action);
const char *pad_button_key(int button);
const char *pad_button_label(int button);
int pad_button_from_key(const char *key);
int pad_button_is_modifier(int button);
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

#ifdef __cplusplus
}
#endif

#endif
