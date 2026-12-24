#include "padbind.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define XI_DPAD_UP 0x0001
#define XI_DPAD_DOWN 0x0002
#define XI_DPAD_LEFT 0x0004
#define XI_DPAD_RIGHT 0x0008
#define XI_START 0x0010
#define XI_BACK 0x0020
#define XI_LS 0x0040
#define XI_RS 0x0080
#define XI_LB 0x0100
#define XI_RB 0x0200
#define XI_A 0x1000
#define XI_B 0x2000
#define XI_X 0x4000
#define XI_Y 0x8000

typedef struct ActionInfo {
    const char *key;
    const char *label;
    int kb;
    int pad_btn;
    const char *fallback;
} ActionInfo;

static const ActionInfo k_actions[PAD_ACT_COUNT] = {
    {"Jump", "Jump", 0x01, 0x1B, "A"},
    {"Interact", "Interact", 0x02, 0x20, "B"},
    {"Confirm", "Confirm", 0x3C, 0x00, "A"},
    {"Cancel", "Cancel", 0x3B, 0x01, "B"},
    {"Grab", "Grab item", 0x7E, -1, "B"},
    {"LightAttack", "Light attack", 0x0C, 0x1C, "X"},
    {"HeavyAttack", "Heavy attack", 0x0D, 0x1D, "Y"},
    {"NormalSkill1", "Normal skill 1", 0x04, -1, "Default"},
    {"NormalSkill2", "Normal skill 2", 0x05, -1, "Default"},
    {"NormalSkill3", "Normal skill 3", 0x06, -1, "Default"},
    {"NormalSkill4", "Normal skill 4", 0x07, -1, "Default"},
    {"CustomSkill1", "Custom skill 1", 0x0E, -1, "Default"},
    {"CustomSkill2", "Custom skill 2", 0x0F, -1, "Default"},
    {"CustomSkill3", "Custom skill 3", 0x10, -1, "Default"},
    {"CustomSkill4", "Custom skill 4", 0x11, -1, "Default"},
    {"CustomSkillChange", "Custom skill change", 0x08, 0x34, "Default"},
    {"Guard", "Guard / weapon stance", 0x03, -1, "LB"},
    {"Dash", "Dash / sheathe", 0x21, 0x27, "LS"},
    {"CameraReset", "Camera reset", 0x0B, 0x28, "RS"},
    {"LockOn", "Lock on", 0x1B, 0x23, "RS"},
    {"Shoot", "Shoot", 0x14, 0x2A, "Default"},
    {"Avoid", "Avoid", 0x18, -1, "Default"},
    {"Roll", "Roll", 0x58, -1, "Default"},
    {"Menu", "Menu", 0x3D, 0x02, "Start"},
    {"Chat", "Chat", 0x39, 0x38, "Back"},
    {"MultiShortcut", "Multi shortcut", 0x37, 0x35, "LT"},
    {"QuickChat", "Quick communication", 0x38, 0x36, "RT"},
    {"DpadUp", "D-pad Up", 0x22, 0x30, "DpadUp"},
    {"DpadDown", "D-pad Down", 0x23, 0x31, "DpadDown"},
    {"DpadLeft", "D-pad Left", 0x24, 0x32, "DpadLeft"},
    {"DpadRight", "D-pad Right", 0x25, 0x33, "DpadRight"},
    {"MainWeapon", "Main weapon", 0x09, 0x21, "Default"},
    {"SubWeapon", "Sub weapon", 0x0A, 0x22, "Default"}
};

static const char *const k_button_keys[PAD_BTN_COUNT] = {
    "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS",
    "Start", "Back", "DpadUp", "DpadDown", "DpadLeft", "DpadRight"
};

static const char *const k_button_labels[PAD_BTN_COUNT] = {
    "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS",
    "Start", "Back", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right"
};

static const uint16_t k_xinput_masks[PAD_BTN_COUNT] = {
    XI_A, XI_B, XI_X, XI_Y, XI_LB, XI_RB, 0, 0, XI_LS, XI_RS,
    XI_START, XI_BACK, XI_DPAD_UP, XI_DPAD_DOWN, XI_DPAD_LEFT, XI_DPAD_RIGHT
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

static void trim_copy(const char *text, char *out, int out_size) {
    int n = 0;
    while (*text == ' ' || *text == '\t') {
        text++;
    }
    while (*text && n + 1 < out_size) {
        out[n++] = *text++;
    }
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\t')) {
        n--;
    }
    out[n] = 0;
}

void pad_config_defaults(PadConfig *cfg) {
    int i;
    memset(cfg, 0, sizeof(*cfg));
    cfg->enabled = 1;
    cfg->trigger_threshold = 30;
    for (i = 0; i < PAD_ACT_COUNT; i++) {
        pad_bind_parse(k_actions[i].fallback, &cfg->bind[i]);
    }
}

void pad_config_game_layout(PadConfig *cfg) {
    pad_config_defaults(cfg);
    pad_bind_parse("B", &cfg->bind[ACT_CONFIRM]);
    pad_bind_parse("A", &cfg->bind[ACT_CANCEL]);
}

const char *pad_action_key(int action) {
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return "";
    }
    return k_actions[action].key;
}

const char *pad_action_label(int action) {
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return "";
    }
    return k_actions[action].label;
}

int pad_action_from_key(const char *key) {
    int i;
    for (i = 0; i < PAD_ACT_COUNT; i++) {
        if (ieq(key, k_actions[i].key)) {
            return i;
        }
    }
    return -1;
}

int pad_action_kb(int action) {
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return -1;
    }
    return k_actions[action].kb;
}

int pad_action_pad_btn(int action) {
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return -1;
    }
    return k_actions[action].pad_btn;
}

const char *pad_button_key(int button) {
    if (button < 0 || button >= PAD_BTN_COUNT) {
        return "";
    }
    return k_button_keys[button];
}

const char *pad_button_label(int button) {
    if (button < 0 || button >= PAD_BTN_COUNT) {
        return "";
    }
    return k_button_labels[button];
}

int pad_button_from_key(const char *key) {
    int i;
    for (i = 0; i < PAD_BTN_COUNT; i++) {
        if (ieq(key, k_button_keys[i]) || ieq(key, k_button_labels[i])) {
            return i;
        }
    }
    if (ieq(key, "L3")) {
        return BTN_LS;
    }
    if (ieq(key, "R3")) {
        return BTN_RS;
    }
    return -1;
}

int pad_button_is_modifier(int button) {
    return button == BTN_LB || button == BTN_RB || button == BTN_LT ||
           button == BTN_RT || button == BTN_LS || button == BTN_RS;
}

uint16_t pad_button_bit(int button) {
    if (button < 0 || button >= PAD_BTN_COUNT) {
        return 0;
    }
    return (uint16_t)(1u << button);
}

uint16_t pad_xinput_mask(int button) {
    if (button < 0 || button >= PAD_BTN_COUNT) {
        return 0;
    }
    return k_xinput_masks[button];
}

int pad_chord_is_keep(PadChord chord) {
    return chord.buttons == PAD_CHORD_KEEP;
}

int pad_chord_parse(const char *text, PadChord *chord) {
    char buf[96];
    char *cursor;
    uint16_t buttons = 0;
    int any = 0;

    trim_copy(text ? text : "", buf, (int)sizeof(buf));
    if (buf[0] == 0 || ieq(buf, "None") || ieq(buf, "Unbound")) {
        chord->buttons = 0;
        return 1;
    }
    if (ieq(buf, "Default") || ieq(buf, "Keep") || ieq(buf, "Game")) {
        chord->buttons = PAD_CHORD_DEFAULT;
        return 1;
    }

    cursor = buf;
    while (*cursor) {
        char token[32];
        int n = 0;
        int button;
        while (*cursor == ' ' || *cursor == '\t' || *cursor == '+') {
            cursor++;
        }
        if (!*cursor) {
            break;
        }
        while (*cursor && *cursor != '+' && n + 1 < (int)sizeof(token)) {
            token[n++] = *cursor++;
        }
        token[n] = 0;
        trim_copy(token, token, (int)sizeof(token));
        button = pad_button_from_key(token);
        if (button < 0) {
            return 0;
        }
        buttons |= pad_button_bit(button);
        any = 1;
    }
    if (!any) {
        return 0;
    }
    chord->buttons = buttons;
    return 1;
}

void pad_chord_format(PadChord chord, char *out, int out_size) {
    int button;
    int used = 0;
    if (!out || out_size <= 0) {
        return;
    }
    out[0] = 0;
    if (pad_chord_is_keep(chord)) {
        snprintf(out, (size_t)out_size, "Default");
        return;
    }
    if (chord.buttons == 0) {
        snprintf(out, (size_t)out_size, "None");
        return;
    }
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        if (!pad_button_is_modifier(button) || (chord.buttons & pad_button_bit(button)) == 0) {
            continue;
        }
        if (used > 0 && used + 1 < out_size) {
            out[used++] = '+';
            out[used] = 0;
        }
        used += snprintf(out + used, (size_t)(out_size - used), "%s", pad_button_key(button));
        if (used >= out_size) {
            out[out_size - 1] = 0;
            return;
        }
    }
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        if (pad_button_is_modifier(button) || (chord.buttons & pad_button_bit(button)) == 0) {
            continue;
        }
        if (used > 0 && used + 1 < out_size) {
            out[used++] = '+';
            out[used] = 0;
        }
        used += snprintf(out + used, (size_t)(out_size - used), "%s", pad_button_key(button));
        if (used >= out_size) {
            out[out_size - 1] = 0;
            return;
        }
    }
}

int pad_bind_parse(const char *text, PadBind *bind) {
    char buf[128];
    char *bar;
    memset(bind, 0, sizeof(*bind));
    trim_copy(text ? text : "", buf, (int)sizeof(buf));
    bar = strchr(buf, '|');
    if (bar) {
        *bar = 0;
        if (!pad_chord_parse(buf, &bind->chord[0]) || !pad_chord_parse(bar + 1, &bind->chord[1])) {
            return 0;
        }
        return 1;
    }
    return pad_chord_parse(buf, &bind->chord[0]);
}

void pad_bind_format(const PadBind *bind, char *out, int out_size) {
    char first[64];
    char second[64];
    pad_chord_format(bind->chord[0], first, (int)sizeof(first));
    if (bind->chord[1].buttons == 0 || pad_chord_is_keep(bind->chord[0])) {
        snprintf(out, (size_t)out_size, "%s", first);
        return;
    }
    pad_chord_format(bind->chord[1], second, (int)sizeof(second));
    snprintf(out, (size_t)out_size, "%s|%s", first, second);
}

static int button_down(const PadState *state, int button, int threshold) {
    uint16_t mask = pad_xinput_mask(button);
    if (threshold < 1) {
        threshold = 1;
    }
    if (button == BTN_LT) {
        return state->lt >= threshold;
    }
    if (button == BTN_RT) {
        return state->rt >= threshold;
    }
    return mask != 0 && (state->buttons & mask) != 0;
}

int pad_chord_down(PadChord chord, const PadState *state, int trigger_threshold) {
    int button;
    int need_face = 0;
    int face_down = 0;
    if (pad_chord_is_keep(chord) || chord.buttons == 0 || !state) {
        return 0;
    }
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        if ((chord.buttons & pad_button_bit(button)) == 0) {
            continue;
        }
        if (pad_button_is_modifier(button)) {
            int has_face = 0;
            int other;
            for (other = 0; other < PAD_BTN_COUNT; other++) {
                if ((chord.buttons & pad_button_bit(other)) && !pad_button_is_modifier(other)) {
                    has_face = 1;
                    break;
                }
            }
            if (has_face) {
                if (!button_down(state, button, trigger_threshold)) {
                    return 0;
                }
                continue;
            }
        }
        need_face = 1;
        if (button_down(state, button, trigger_threshold)) {
            face_down = 1;
        }
    }
    return !need_face || face_down;
}

int pad_bind_down(const PadBind *bind, const PadState *state, int trigger_threshold) {
    if (!bind) {
        return 0;
    }
    return pad_chord_down(bind->chord[0], state, trigger_threshold) ||
           pad_chord_down(bind->chord[1], state, trigger_threshold);
}

uint16_t pad_state_bits(const PadState *state, int trigger_threshold) {
    uint16_t bits = 0;
    int button;
    if (!state) {
        return 0;
    }
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        if (button_down(state, button, trigger_threshold)) {
            bits |= pad_button_bit(button);
        }
    }
    return bits;
}
