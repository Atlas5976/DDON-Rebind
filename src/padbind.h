#ifndef PADBIND_H
#define PADBIND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PAD_ACT_COUNT 20
#define PAD_SRC_COUNT 21

enum {
    ACT_JUMP = 0,
    ACT_INTERACT,
    ACT_LIGHT,
    ACT_HEAVY,
    ACT_GUARD,
    ACT_SKILLMOD,
    ACT_MULTI,
    ACT_QUICKCHAT,
    ACT_DASH,
    ACT_CAMRESET,
    ACT_MENU,
    ACT_CHAT,
    ACT_DPAD_UP,
    ACT_DPAD_DOWN,
    ACT_DPAD_LEFT,
    ACT_DPAD_RIGHT,
    ACT_MOVE_X,
    ACT_MOVE_Y,
    ACT_CAM_X,
    ACT_CAM_Y
};

enum {
    SRC_NONE = 0,
    SRC_A,
    SRC_B,
    SRC_X,
    SRC_Y,
    SRC_LB,
    SRC_RB,
    SRC_LT,
    SRC_RT,
    SRC_LS,
    SRC_RS,
    SRC_START,
    SRC_BACK,
    SRC_DPAD_UP,
    SRC_DPAD_DOWN,
    SRC_DPAD_LEFT,
    SRC_DPAD_RIGHT,
    SRC_LX,
    SRC_LY,
    SRC_RX,
    SRC_RY
};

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
    int left_deadzone;
    int right_deadzone;
    int invert[4]; /* move x, move y, camera x, camera y */
    int bind[PAD_ACT_COUNT];
} PadConfig;

void pad_config_defaults(PadConfig *cfg);
int pad_action_is_axis(int action);
int pad_source_is_axis(int source);
const char *pad_action_key(int action);
const char *pad_action_label(int action);
const char *pad_source_key(int source);
const char *pad_source_label(int source);
int pad_action_from_key(const char *key);
int pad_source_from_key(const char *key);
int pad_default_source(int action);

void pad_apply_deadzone(PadState *state, const PadConfig *cfg);
int pad_source_down(const PadState *state, int source, const PadConfig *cfg);
int16_t pad_source_axis(const PadState *state, int source);
void pad_remap(const PadState *physical, PadState *virtual_state, const PadConfig *cfg);

/* Returns 1 when the keystroke was rewritten. Stick diagonals are left alone. */
int pad_remap_keystroke(uint16_t physical_vk, uint16_t *virtual_vk, const PadConfig *cfg);

#ifdef __cplusplus
}
#endif

#endif
