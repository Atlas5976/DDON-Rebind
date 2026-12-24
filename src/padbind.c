#include "padbind.h"

#include <ctype.h>
#include <string.h>

#define BTN_DPAD_UP 0x0001
#define BTN_DPAD_DOWN 0x0002
#define BTN_DPAD_LEFT 0x0004
#define BTN_DPAD_RIGHT 0x0008
#define BTN_START 0x0010
#define BTN_BACK 0x0020
#define BTN_LS 0x0040
#define BTN_RS 0x0080
#define BTN_LB 0x0100
#define BTN_RB 0x0200
#define BTN_A 0x1000
#define BTN_B 0x2000
#define BTN_X 0x4000
#define BTN_Y 0x8000

#define VK_A 0x5800
#define VK_B 0x5801
#define VK_X 0x5802
#define VK_Y 0x5803
#define VK_RB 0x5804
#define VK_LB 0x5805
#define VK_LT 0x5806
#define VK_RT 0x5807
#define VK_DUP 0x5810
#define VK_DDOWN 0x5811
#define VK_DLEFT 0x5812
#define VK_DRIGHT 0x5813
#define VK_START 0x5814
#define VK_BACK 0x5815
#define VK_LS 0x5816
#define VK_RS 0x5817
#define VK_LUP 0x5820
#define VK_LDOWN 0x5821
#define VK_LRIGHT 0x5822
#define VK_LLEFT 0x5823
#define VK_RUP 0x5830
#define VK_RDOWN 0x5831
#define VK_RRIGHT 0x5832
#define VK_RLEFT 0x5833

static const char *const k_action_keys[PAD_ACT_COUNT] = {
    "Jump", "Interact", "LightAttack", "HeavyAttack", "Guard", "SkillModifier",
    "MultiShortcut", "QuickChat", "Dash", "CameraReset", "Menu", "Chat",
    "DpadUp", "DpadDown", "DpadLeft", "DpadRight", "MoveX", "MoveY", "CameraX", "CameraY"
};

static const char *const k_action_labels[PAD_ACT_COUNT] = {
    "Jump / Cancel",
    "Interact / Grab / Confirm",
    "Normal skill (X)",
    "Normal skill (Y)",
    "Guard / skill modifier (LB)",
    "Skill modifier (RB)",
    "Multi shortcut (LT)",
    "Quick communication (RT)",
    "Dash / sheathe (LS)",
    "Camera reset (RS)",
    "Menu (Start)",
    "Chat (Back)",
    "D-pad Up",
    "D-pad Down",
    "D-pad Left",
    "D-pad Right",
    "Move left / right",
    "Move forward / back",
    "Camera left / right",
    "Camera up / down"
};

static const char *const k_source_keys[PAD_SRC_COUNT] = {
    "None", "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS",
    "Start", "Back", "DpadUp", "DpadDown", "DpadLeft", "DpadRight",
    "LeftStickX", "LeftStickY", "RightStickX", "RightStickY"
};

static const char *const k_source_labels[PAD_SRC_COUNT] = {
    "Unbound", "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS",
    "Start", "Back", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right",
    "Left stick X", "Left stick Y", "Right stick X", "Right stick Y"
};

static const int k_default_source[PAD_ACT_COUNT] = {
    SRC_A, SRC_B, SRC_X, SRC_Y, SRC_LB, SRC_RB, SRC_LT, SRC_RT,
    SRC_LS, SRC_RS, SRC_START, SRC_BACK,
    SRC_DPAD_UP, SRC_DPAD_DOWN, SRC_DPAD_LEFT, SRC_DPAD_RIGHT,
    SRC_LX, SRC_LY, SRC_RX, SRC_RY
};

static const uint16_t k_action_button[PAD_ACT_COUNT] = {
    BTN_A, BTN_B, BTN_X, BTN_Y, BTN_LB, BTN_RB, 0, 0,
    BTN_LS, BTN_RS, BTN_START, BTN_BACK,
    BTN_DPAD_UP, BTN_DPAD_DOWN, BTN_DPAD_LEFT, BTN_DPAD_RIGHT,
    0, 0, 0, 0
};

static const uint16_t k_action_vk[PAD_ACT_COUNT] = {
    VK_A, VK_B, VK_X, VK_Y, VK_LB, VK_RB, VK_LT, VK_RT,
    VK_LS, VK_RS, VK_START, VK_BACK,
    VK_DUP, VK_DDOWN, VK_DLEFT, VK_DRIGHT,
    0, 0, 0, 0
};

static int ieq(const char *a, const char *b) {
    if (!a || !b) {
        return 0;
    }
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == *b;
}

static int16_t clamp_invert(int16_t value) {
    if (value == (int16_t)-32768) {
        return 32767;
    }
    return (int16_t)-value;
}

static int16_t apply_deadzone_axis(int16_t value, int deadzone) {
    int mag = value < 0 ? -value : value;
    if (deadzone < 0) {
        deadzone = 0;
    }
    if (mag <= deadzone) {
        return 0;
    }
    return value;
}

void pad_config_defaults(PadConfig *cfg) {
    int i;
    memset(cfg, 0, sizeof(*cfg));
    cfg->enabled = 1;
    cfg->trigger_threshold = 30;
    cfg->left_deadzone = 7849;
    cfg->right_deadzone = 8689;
    for (i = 0; i < PAD_ACT_COUNT; i++) {
        cfg->bind[i] = k_default_source[i];
    }
}

int pad_action_is_axis(int action) {
    return action >= ACT_MOVE_X && action <= ACT_CAM_Y;
}

int pad_source_is_axis(int source) {
    return source >= SRC_LX && source <= SRC_RY;
}

const char *pad_action_key(int action) {
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return "";
    }
    return k_action_keys[action];
}

const char *pad_action_label(int action) {
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return "";
    }
    return k_action_labels[action];
}

const char *pad_source_key(int source) {
    if (source < 0 || source >= PAD_SRC_COUNT) {
        return "None";
    }
    return k_source_keys[source];
}

const char *pad_source_label(int source) {
    if (source < 0 || source >= PAD_SRC_COUNT) {
        return "Unbound";
    }
    return k_source_labels[source];
}

int pad_action_from_key(const char *key) {
    int i;
    for (i = 0; i < PAD_ACT_COUNT; i++) {
        if (ieq(key, k_action_keys[i])) {
            return i;
        }
    }
    return -1;
}

int pad_source_from_key(const char *key) {
    int i;
    for (i = 0; i < PAD_SRC_COUNT; i++) {
        if (ieq(key, k_source_keys[i]) || ieq(key, k_source_labels[i])) {
            return i;
        }
    }
    return -1;
}

int pad_default_source(int action) {
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return SRC_NONE;
    }
    return k_default_source[action];
}

void pad_apply_deadzone(PadState *state, const PadConfig *cfg) {
    state->lx = apply_deadzone_axis(state->lx, cfg->left_deadzone);
    state->ly = apply_deadzone_axis(state->ly, cfg->left_deadzone);
    state->rx = apply_deadzone_axis(state->rx, cfg->right_deadzone);
    state->ry = apply_deadzone_axis(state->ry, cfg->right_deadzone);
}

int16_t pad_source_axis(const PadState *state, int source) {
    switch (source) {
    case SRC_LX: return state->lx;
    case SRC_LY: return state->ly;
    case SRC_RX: return state->rx;
    case SRC_RY: return state->ry;
    default: return 0;
    }
}

int pad_source_down(const PadState *state, int source, const PadConfig *cfg) {
    int threshold = cfg->trigger_threshold;
    if (threshold < 1) {
        threshold = 1;
    }
    if (threshold > 255) {
        threshold = 255;
    }
    switch (source) {
    case SRC_A: return (state->buttons & BTN_A) != 0;
    case SRC_B: return (state->buttons & BTN_B) != 0;
    case SRC_X: return (state->buttons & BTN_X) != 0;
    case SRC_Y: return (state->buttons & BTN_Y) != 0;
    case SRC_LB: return (state->buttons & BTN_LB) != 0;
    case SRC_RB: return (state->buttons & BTN_RB) != 0;
    case SRC_LT: return state->lt >= threshold;
    case SRC_RT: return state->rt >= threshold;
    case SRC_LS: return (state->buttons & BTN_LS) != 0;
    case SRC_RS: return (state->buttons & BTN_RS) != 0;
    case SRC_START: return (state->buttons & BTN_START) != 0;
    case SRC_BACK: return (state->buttons & BTN_BACK) != 0;
    case SRC_DPAD_UP: return (state->buttons & BTN_DPAD_UP) != 0;
    case SRC_DPAD_DOWN: return (state->buttons & BTN_DPAD_DOWN) != 0;
    case SRC_DPAD_LEFT: return (state->buttons & BTN_DPAD_LEFT) != 0;
    case SRC_DPAD_RIGHT: return (state->buttons & BTN_DPAD_RIGHT) != 0;
    case SRC_LX: return state->lx > 16000 || state->lx < -16000;
    case SRC_LY: return state->ly > 16000 || state->ly < -16000;
    case SRC_RX: return state->rx > 16000 || state->rx < -16000;
    case SRC_RY: return state->ry > 16000 || state->ry < -16000;
    default: return 0;
    }
}

static uint8_t source_trigger_value(const PadState *state, int source, const PadConfig *cfg) {
    if (source == SRC_LT) {
        return state->lt;
    }
    if (source == SRC_RT) {
        return state->rt;
    }
    return pad_source_down(state, source, cfg) ? 255 : 0;
}

void pad_remap(const PadState *physical, PadState *virtual_state, const PadConfig *cfg) {
    PadState src = *physical;
    int action;

    memset(virtual_state, 0, sizeof(*virtual_state));
    if (!cfg->enabled) {
        *virtual_state = *physical;
        return;
    }

    pad_apply_deadzone(&src, cfg);

    for (action = 0; action < PAD_ACT_COUNT; action++) {
        int source = cfg->bind[action];
        if (source <= SRC_NONE || source >= PAD_SRC_COUNT) {
            continue;
        }
        if (action == ACT_MULTI) {
            virtual_state->lt = source_trigger_value(&src, source, cfg);
        } else if (action == ACT_QUICKCHAT) {
            virtual_state->rt = source_trigger_value(&src, source, cfg);
        } else if (pad_action_is_axis(action)) {
            int16_t value = 0;
            if (pad_source_is_axis(source)) {
                value = pad_source_axis(&src, source);
            } else if (pad_source_down(&src, source, cfg)) {
                value = 32767;
            }
            if (cfg->invert[action - ACT_MOVE_X]) {
                value = clamp_invert(value);
            }
            switch (action) {
            case ACT_MOVE_X: virtual_state->lx = value; break;
            case ACT_MOVE_Y: virtual_state->ly = value; break;
            case ACT_CAM_X: virtual_state->rx = value; break;
            case ACT_CAM_Y: virtual_state->ry = value; break;
            default: break;
            }
        } else if (pad_source_down(&src, source, cfg)) {
            virtual_state->buttons |= k_action_button[action];
        }
    }
}

static int source_from_vk(uint16_t vk) {
    switch (vk) {
    case VK_A: return SRC_A;
    case VK_B: return SRC_B;
    case VK_X: return SRC_X;
    case VK_Y: return SRC_Y;
    case VK_LB: return SRC_LB;
    case VK_RB: return SRC_RB;
    case VK_LT: return SRC_LT;
    case VK_RT: return SRC_RT;
    case VK_LS: return SRC_LS;
    case VK_RS: return SRC_RS;
    case VK_START: return SRC_START;
    case VK_BACK: return SRC_BACK;
    case VK_DUP: return SRC_DPAD_UP;
    case VK_DDOWN: return SRC_DPAD_DOWN;
    case VK_DLEFT: return SRC_DPAD_LEFT;
    case VK_DRIGHT: return SRC_DPAD_RIGHT;
    default: return SRC_NONE;
    }
}

static int action_for_source(const PadConfig *cfg, int source) {
    int action;
    int found = -1;
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        if (cfg->bind[action] == source && !pad_action_is_axis(action)) {
            if (found >= 0) {
                return found;
            }
            found = action;
        }
    }
    return found;
}

static int axis_action_for_source(const PadConfig *cfg, int source) {
    int action;
    for (action = ACT_MOVE_X; action <= ACT_CAM_Y; action++) {
        if (cfg->bind[action] == source) {
            return action;
        }
    }
    return -1;
}

static uint16_t axis_vk(int action, int positive) {
    switch (action) {
    case ACT_MOVE_X: return positive ? VK_LRIGHT : VK_LLEFT;
    case ACT_MOVE_Y: return positive ? VK_LUP : VK_LDOWN;
    case ACT_CAM_X: return positive ? VK_RRIGHT : VK_RLEFT;
    case ACT_CAM_Y: return positive ? VK_RUP : VK_RDOWN;
    default: return 0;
    }
}

int pad_remap_keystroke(uint16_t physical_vk, uint16_t *virtual_vk, const PadConfig *cfg) {
    int source;
    int action;
    int positive;
    int physical_axis;

    if (!cfg->enabled) {
        *virtual_vk = physical_vk;
        return 0;
    }

    source = source_from_vk(physical_vk);
    if (source != SRC_NONE) {
        action = action_for_source(cfg, source);
        if (action < 0) {
            *virtual_vk = 0;
            return 1;
        }
        *virtual_vk = k_action_vk[action];
        return *virtual_vk != physical_vk;
    }

    physical_axis = SRC_NONE;
    positive = 0;
    switch (physical_vk) {
    case VK_LRIGHT: physical_axis = SRC_LX; positive = 1; break;
    case VK_LLEFT: physical_axis = SRC_LX; positive = 0; break;
    case VK_LUP: physical_axis = SRC_LY; positive = 1; break;
    case VK_LDOWN: physical_axis = SRC_LY; positive = 0; break;
    case VK_RRIGHT: physical_axis = SRC_RX; positive = 1; break;
    case VK_RLEFT: physical_axis = SRC_RX; positive = 0; break;
    case VK_RUP: physical_axis = SRC_RY; positive = 1; break;
    case VK_RDOWN: physical_axis = SRC_RY; positive = 0; break;
    default: break;
    }
    if (physical_axis == SRC_NONE) {
        *virtual_vk = physical_vk;
        return 0;
    }

    action = axis_action_for_source(cfg, physical_axis);
    if (action < 0) {
        *virtual_vk = 0;
        return 1;
    }
    if (cfg->invert[action - ACT_MOVE_X]) {
        positive = !positive;
    }
    *virtual_vk = axis_vk(action, positive);
    return *virtual_vk != physical_vk;
}
