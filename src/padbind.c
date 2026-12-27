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
    int kb2;
    int pad_btn;
    int tab;
    const char *fallback;
} ActionInfo;

enum {
    TAB_CHARACTER = 0,
    TAB_JOB,
    TAB_TOOLS,
    TAB_MENU
};

static const char *const k_tab_labels[PAD_TAB_COUNT] = {
    "Character",
    "Job",
    "Tools",
    "Menus",
    "Options"
};

typedef struct OptionInfo {
    const char *key;
    const char *label;
    const char *hint;
    int fallback;
} OptionInfo;

static const OptionInfo k_options[PAD_OPT_COUNT] = {
    {"PaletteChords", "Palette chords for custom skills",
     "For advanced users: bindings may break when this is off. On, custom skills 1 and 2 use the Left Palette button "
     "as part of their chord and custom skills 3 and 4 use the Right Palette button, matching the base game. Off, "
     "custom skills take any chord, and nothing checks those chords against your other bindings, so actions such as "
     "Linking Throw or Throw Rope may need rebinding.",
     1}
};

/* Indices follow the PC client's key-custom table. Interact writes the touch
 * slot. Grab has no key-custom slot of its own: the client copies touch into
 * the lift bit, and the input hook serves the second touch query from Grab.
 * Grab also writes the lift prompt slot. */
static const ActionInfo k_actions[PAD_ACT_COUNT] = {
    {"Jump", "Jump", 0x01, -1, 0x1B, TAB_CHARACTER, "A"},
    {"Interact", "Interact", 0x02, -1, 0x20, TAB_CHARACTER, "B"},
    {"Grab", "Grab", -1, -1, 0x24, TAB_CHARACTER, "B"},
    {"HoldWeapon", "Hold weapon", 0x03, -1, -1, TAB_CHARACTER, "Default"},
    {"Dash", "Dash", 0x21, 0x51, 0x27, TAB_CHARACTER, "LS"},
    {"AutoRun", "Auto-run", 0x20, -1, -1, TAB_CHARACTER, "Default"},
    {"NormalSkill1", "Normal skill 1", 0x0C, -1, 0x1C, TAB_CHARACTER, "X"},
    {"NormalSkill2", "Normal skill 2", 0x0D, -1, 0x1D, TAB_CHARACTER, "Y"},
    {"NormalSkill3", "Normal skill 3", 0x06, -1, -1, TAB_CHARACTER, "Default"},
    {"NormalSkill4", "Normal skill 4", 0x07, -1, -1, TAB_CHARACTER, "Default"},
    {"CustomSkill1", "Custom skill 1", 0x10, -1, -1, TAB_CHARACTER, "Default"},
    {"CustomSkill2", "Custom skill 2", 0x11, -1, -1, TAB_CHARACTER, "Default"},
    {"CustomSkill3", "Custom skill 3", 0x0E, -1, -1, TAB_CHARACTER, "Default"},
    {"CustomSkill4", "Custom skill 4", 0x0F, -1, -1, TAB_CHARACTER, "Default"},
    {"CustomSkillExtra", "Custom skill extra input", 0x81, -1, -1, TAB_CHARACTER, "Default"},
    {"CustomSkillChange", "Custom skill palette", 0x08, -1, 0x34, TAB_CHARACTER, "Default"},
    {"Shake", "Shake while clinging", 0x17, -1, -1, TAB_CHARACTER, "Default"},
    {"Guard", "Left Palette", 0x0A, -1, -1, TAB_JOB, "LB"},
    {"Attract", "Right Palette", 0x09, -1, -1, TAB_JOB, "RB"},
    {"LinkingThrow", "Job action 3", 0x19, -1, -1, TAB_JOB, "Default"},
    {"JobAction1", "Job action 4", 0x04, -1, -1, TAB_JOB, "Default"},
    {"JobAction2", "Job action 5", 0x05, 0x83, -1, TAB_JOB, "Default"},
    {"JobAction3", "Job action 6", 0x18, -1, -1, TAB_JOB, "Default"},
    {"Roll", "Job action 7", 0x58, -1, -1, TAB_JOB, "Default"},
    {"ThrowRope", "Job action 8", 0x5A, -1, -1, TAB_JOB, "Default"},
    {"ElixirChange", "Job action 9", 0x59, -1, -1, TAB_JOB, "Default"},
    {"LockOn", "Job action 10", 0x1B, -1, 0x23, TAB_JOB, "RS"},
    {"Aim", "Job action 11", 0x16, -1, -1, TAB_JOB, "Default"},
    {"Shoot", "Job action 12", 0x14, 0x84, 0x2A, TAB_JOB, "Default"},
    {"ChangeStance", "Job action 13", 0x5C, -1, -1, TAB_JOB, "Default"},
    {"Reload", "Job action 14", 0x57, -1, -1, TAB_JOB, "Default"},
    {"SwitchArrows", "Job action 15", 0x56, -1, -1, TAB_JOB, "Default"},
    {"KeenSight", "Job action 16", 0x12, -1, -1, TAB_JOB, "Default"},
    {"CameraReset", "Camera reset", 0x0B, 0x52, 0x28, TAB_TOOLS, "RS"},
    {"Chat", "Chat", 0x39, 0x50, 0x38, TAB_TOOLS, "Back"},
    {"Minimap", "Activate mini-map", 0x69, -1, -1, TAB_TOOLS, "Default"},
    {"MinimapScale", "Mini-map scale", 0x6A, -1, -1, TAB_TOOLS, "Default"},
    {"MinimapLock", "Mini-map lock", 0x6B, -1, -1, TAB_TOOLS, "Default"},
    {"MinimapMarker", "Mini-map marker", 0x6C, -1, -1, TAB_TOOLS, "Default"},
    {"MapCursor", "Map cursor speed", 0x6D, -1, -1, TAB_TOOLS, "Default"},
    {"MultiShortcut", "Multi shortcut", 0x37, -1, 0x35, TAB_TOOLS, "LT"},
    {"QuickChat", "Simple communication", 0x38, -1, 0x36, TAB_TOOLS, "RT"},
    {"OpenItemBag", "Open item bag", 0x30, -1, -1, TAB_TOOLS, "None"},
    {"OpenStatus", "Open status and equipment", 0x2F, -1, -1, TAB_TOOLS, "None"},
    {"OpenQuestLog", "Open quest log", 0x34, -1, -1, TAB_TOOLS, "None"},
    {"OpenMap", "Open map", 0x36, -1, -1, TAB_TOOLS, "None"},
    {"OpenTutorial", "Open tutorials", 0x33, -1, -1, TAB_TOOLS, "None"},
    {"OpenParty", "Open party", 0x32, -1, -1, TAB_TOOLS, "None"},
    {"OpenCommunity", "Open community list", 0x35, -1, -1, TAB_TOOLS, "None"},
    {"OpenGameConfig", "Open game config", 0x31, -1, -1, TAB_TOOLS, "None"},
    {"Menu", "Game menu", 0x2E, 0x3D, 0x02, TAB_MENU, "Start"},
    {"Confirm", "Confirm", 0x3C, -1, 0x00, TAB_MENU, "A"},
    {"Cancel", "Cancel", 0x3B, -1, 0x01, TAB_MENU, "B"},
    {"UiX", "Menu X", 0x3E, -1, -1, TAB_MENU, "X"},
    {"UiY", "Menu Y", 0x3F, -1, -1, TAB_MENU, "Y"},
    {"UiLB", "Menu LB", 0x40, -1, -1, TAB_MENU, "LB"},
    {"UiRB", "Menu RB", 0x41, -1, -1, TAB_MENU, "RB"},
    {"UiLT", "Menu LT", 0x42, -1, -1, TAB_MENU, "LT"},
    {"UiRT", "Menu RT", 0x43, -1, -1, TAB_MENU, "RT"},
    {"ItemMoveUp", "Item move up", 0x22, -1, 0x30, TAB_MENU, "DpadUp"},
    {"ItemMoveDown", "Item move down", 0x23, -1, 0x31, TAB_MENU, "DpadDown"},
    {"ItemMoveLeft", "Item move left", 0x24, -1, 0x32, TAB_MENU, "DpadLeft"},
    {"ItemMoveRight", "Item move right", 0x25, -1, 0x33, TAB_MENU, "DpadRight"}
};

static const struct {
    const char *alias;
    const char *key;
} k_aliases[] = {
    {"LightAttack", "NormalSkill1"},
    {"HeavyAttack", "NormalSkill2"},
    {"Avoid", "JobAction3"},
    {"DpadUp", "ItemMoveUp"},
    {"DpadDown", "ItemMoveDown"},
    {"DpadLeft", "ItemMoveLeft"},
    {"DpadRight", "ItemMoveRight"}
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
    for (i = 0; i < PAD_OPT_COUNT; i++) {
        pad_option_set(cfg, i, k_options[i].fallback);
    }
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

const char *pad_action_hint(int action) {
    static const char *const hints[PAD_ACT_COUNT] = {
        "Makes your character jump.",
        "Uses the prompt on a nearby object, or helps an ally who cannot act.",
        "Grabs a foe, clings to a large enemy, or pins a target you can hold.",
        "Draws your weapon, or puts it away while you are standing still.",
        "Starts a dash while you are moving.",
        "Starts running and keeps running without holding the stick forward.",
        "Uses your job's first normal skill.",
        "Uses your job's second normal skill, except Hunter and Element Archer, whose controller reads Job action 15 instead.",
        "Uses your job's third normal skill, on jobs that have one.",
        "Uses your job's fourth normal skill, on jobs that have one.",
        "Uses the custom skill in slot 1.",
        "Uses the custom skill in slot 2.",
        "Uses the custom skill in slot 3.",
        "Uses the custom skill in slot 4.",
        "Supplies the extra press some custom skills ask for after they start.",
        "Switches between the main and sub custom-skill palettes.",
        "Shakes the enemy while you are clinging to it.",
        "Hold this to show the left custom-skill palette.\nFighter: Guard\nSeeker: Rope Stance\nShield Sage: Shield Lock\nElement Archer: Seeker Stance\nHigh Scepter: Will Stance",
        "Hold this to show the right custom-skill palette.\nHunter: Explosive Stance\nShield Sage: Attract\nElement Archer: True Aid Stance",
        "Fighter: Linking Throw\nSeeker: Linking Throw\nWarrior: Linking Throw",
        "Priest: Holy Aura\nShield Sage: Force Enchantment\nAlchemist: Elixir\nSpirit Lancer: Heal Boost\nHigh Scepter: Back Leap, then Return Shift",
        "Priest: Field Shift\nShield Sage: Force Burst\nSpirit Lancer: Attack Boost\nHigh Scepter: Ruin Blade",
        "Sorcerer: Back Move\nWarrior: Brace\nAlchemist: Alchemical Fuga\nSpirit Lancer: Scáth Move",
        "Seeker: Forward Roll\nHigh Scepter: Dodge Counter Slash",
        "Keyboard only: the client reads this from the keyboard, never the controller. On a controller, Seeker throws the rope with Job action 12 while holding Rope Stance.",
        "Alchemist: Change Elixir",
        "Fighter: Lock-on\nSeeker: Lock-on\nHunter: Lock-on\nPriest: Lock-on\nShield Sage: Lock-on\nSorcerer: Lock-on\nWarrior: Lock-on\nElement Archer: Lock-on\nAlchemist: Lock-on\nSpirit Lancer: Lock-on\nHigh Scepter: Lock-on",
        "Keyboard only: the client reads this from the keyboard, never the controller.",
        "Seeker: Throw Rope (while holding Rope Stance)\nHunter: Loose\nElement Archer: Seeker / True Aid Arrow\nHigh Scepter: Will Marker (while holding Will Stance)",
        "Keyboard only: the client reads this from the keyboard, never the controller. On a controller the palettes change stance.",
        "Hunter: Reload\nElement Archer: Magick Eye Transference",
        "Hunter: Switch Arrows\nElement Archer: Healing Shroud",
        "Hunter: Keen Sight\nSorcerer: Chanting\nHigh Scepter: Camera control during Ruin Blade lock-on",
        "Moves the camera back behind your character.",
        "Opens chat, or closes chat when it is already open.",
        "Shows or hides the mini-map.",
        "Changes the mini-map to its other scale.",
        "Locks or unlocks the mini-map orientation.",
        "Places a marker on the map, or clears the marker already there.",
        "Moves the map cursor faster while this button is held.",
        "Hold this to open the shortcut palette, then choose a registered item or menu.",
        "Hold this to open the simple communication palette.",
        "Opens the item bag from the field, and starts unbound.",
        "Opens status and equipment from the field, and starts unbound.",
        "Opens the quest log from the field, and starts unbound.",
        "Opens the map from the field, and starts unbound.",
        "Opens the tutorials from the field, and starts unbound.",
        "Opens the party menu from the field, and starts unbound.",
        "Opens the community list from the field, and starts unbound.",
        "Opens game config from the field, and starts unbound.",
        "Opens the game menu, or closes it when the menu is already open.",
        "Confirms the current menu choice.",
        "Cancels the current menu choice, or goes back one screen.",
        "Opens the submenu on menu screens.",
        "Switches item and equipment details on or off.",
        "Moves to the previous menu tab.",
        "Moves to the next menu tab.",
        "Uses the menu action assigned to the left trigger.",
        "Uses the menu action assigned to the right trigger.",
        "Moves the selected item upward.",
        "Moves the selected item downward.",
        "Moves the selected item to the left.",
        "Moves the selected item to the right."
    };
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return "";
    }
    return hints[action];
}

int pad_action_from_key(const char *key) {
    int i;
    for (i = 0; i < PAD_ACT_COUNT; i++) {
        if (ieq(key, k_actions[i].key)) {
            return i;
        }
    }
    for (i = 0; i < (int)(sizeof(k_aliases) / sizeof(k_aliases[0])); i++) {
        if (ieq(key, k_aliases[i].alias)) {
            return pad_action_from_key(k_aliases[i].key);
        }
    }
    return -1;
}

int pad_action_kb(int action) {
    return pad_action_kb_at(action, 0);
}

int pad_action_kb_count(int action) {
    if (action < 0 || action >= PAD_ACT_COUNT || k_actions[action].kb < 0) {
        return 0;
    }
    return k_actions[action].kb2 >= 0 ? 2 : 1;
}

int pad_action_kb_at(int action, int which) {
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return -1;
    }
    if (which == 0) {
        return k_actions[action].kb;
    }
    if (which == 1) {
        return k_actions[action].kb2;
    }
    return -1;
}

int pad_action_pad_btn(int action) {
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return -1;
    }
    return k_actions[action].pad_btn;
}

/* sPadExt slots that only drive HUD button guides: the palette labels read the
 * weapon slots, and the game-menu guide reads its own slot next to Start. */
static const struct {
    int action;
    int slot;
} k_extra_pad_slots[] = {
    {ACT_GUARD, 0x22},
    {ACT_ATTRACT, 0x21},
    {ACT_SKILL3, 0x1E},
    {ACT_SKILL4, 0x1F},
    {ACT_MENU, 0x37}
};

int pad_action_pad_slot_count(int action) {
    int count = pad_action_pad_btn(action) >= 0 ? 1 : 0;
    size_t i;
    for (i = 0; i < sizeof(k_extra_pad_slots) / sizeof(k_extra_pad_slots[0]); i++) {
        if (k_extra_pad_slots[i].action == action) {
            count++;
        }
    }
    return count;
}

int pad_action_pad_slot_at(int action, int which) {
    size_t i;
    if (action < 0 || action >= PAD_ACT_COUNT || which < 0) {
        return -1;
    }
    if (k_actions[action].pad_btn >= 0) {
        if (which == 0) {
            return k_actions[action].pad_btn;
        }
        which--;
    }
    for (i = 0; i < sizeof(k_extra_pad_slots) / sizeof(k_extra_pad_slots[0]); i++) {
        if (k_extra_pad_slots[i].action != action) {
            continue;
        }
        if (which == 0) {
            return k_extra_pad_slots[i].slot;
        }
        which--;
    }
    return -1;
}

int pad_action_tab(int action) {
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return -1;
    }
    return k_actions[action].tab;
}

int pad_tab_count(void) {
    return PAD_TAB_COUNT;
}

const char *pad_tab_label(int tab) {
    if (tab < 0 || tab >= PAD_TAB_COUNT) {
        return "";
    }
    return k_tab_labels[tab];
}

int pad_tab_action_count(int tab) {
    int action;
    int count = 0;
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        if (k_actions[action].tab == tab) {
            count++;
        }
    }
    return count;
}

int pad_tab_action(int tab, int row) {
    int action;
    int seen = 0;
    if (tab < 0 || tab >= PAD_TAB_COUNT || row < 0) {
        return -1;
    }
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        if (k_actions[action].tab != tab) {
            continue;
        }
        if (seen == row) {
            return action;
        }
        seen++;
    }
    return -1;
}

int pad_tab_row(int action) {
    int other;
    int row = 0;
    int tab = pad_action_tab(action);
    if (tab < 0) {
        return -1;
    }
    for (other = 0; other < action; other++) {
        if (k_actions[other].tab == tab) {
            row++;
        }
    }
    return row;
}

const char *pad_option_key(int option) {
    if (option < 0 || option >= PAD_OPT_COUNT) {
        return "";
    }
    return k_options[option].key;
}

const char *pad_option_label(int option) {
    if (option < 0 || option >= PAD_OPT_COUNT) {
        return "";
    }
    return k_options[option].label;
}

const char *pad_option_hint(int option) {
    if (option < 0 || option >= PAD_OPT_COUNT) {
        return "";
    }
    return k_options[option].hint;
}

int pad_option_default(int option) {
    if (option < 0 || option >= PAD_OPT_COUNT) {
        return 0;
    }
    return k_options[option].fallback;
}

int pad_option_get(const PadConfig *cfg, int option) {
    if (!cfg) {
        return 0;
    }
    switch (option) {
    case OPT_PALETTE_CHORDS:
        return cfg->palette_chords;
    default:
        return 0;
    }
}

void pad_option_set(PadConfig *cfg, int option, int value) {
    if (!cfg) {
        return;
    }
    switch (option) {
    case OPT_PALETTE_CHORDS:
        cfg->palette_chords = value ? 1 : 0;
        break;
    default:
        break;
    }
}

int pad_palette_action(int action) {
    switch (action) {
    case ACT_CUSTOM1:
    case ACT_CUSTOM2:
        return ACT_GUARD;
    case ACT_CUSTOM3:
    case ACT_CUSTOM4:
        return ACT_ATTRACT;
    default:
        return -1;
    }
}

uint16_t pad_modifier_bits(void) {
    uint16_t bits = 0;
    int button;
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        if (pad_button_is_modifier(button)) {
            bits |= pad_button_bit(button);
        }
    }
    return bits;
}

uint16_t pad_palette_buttons(const PadConfig *cfg, int palette_action) {
    PadChord chord;
    if (!cfg || (palette_action != ACT_GUARD && palette_action != ACT_ATTRACT)) {
        return 0;
    }
    chord = cfg->bind[palette_action].chord[0];
    if (pad_chord_is_keep(chord)) {
        PadBind fallback;
        pad_bind_parse(k_actions[palette_action].fallback, &fallback);
        chord = fallback.chord[0];
    }
    /* The game only chords through modifier buttons, so a palette on a face button cannot lead a chord. */
    if (chord.buttons == 0 || (chord.buttons & (uint16_t)~pad_modifier_bits()) != 0) {
        return 0;
    }
    return chord.buttons;
}

static int palette_is_shipped(const PadConfig *cfg, int palette_action) {
    PadBind fallback;
    PadChord chord = cfg->bind[palette_action].chord[0];
    pad_bind_parse(k_actions[palette_action].fallback, &fallback);
    return pad_chord_is_keep(chord) || chord.buttons == fallback.chord[0].buttons;
}

int pad_effective_bind(const PadConfig *cfg, int action, uint16_t default_face, PadBind *out) {
    const PadBind *bind;
    uint16_t palette;
    int palette_action;
    int i;
    if (!cfg || action < 0 || action >= PAD_ACT_COUNT || !out) {
        return 0;
    }
    bind = &cfg->bind[action];
    *out = *bind;
    palette_action = pad_palette_action(action);
    palette = cfg->palette_chords ? pad_palette_buttons(cfg, palette_action) : 0;
    if (!palette) {
        return !pad_chord_is_keep(bind->chord[0]);
    }
    if (pad_chord_is_keep(bind->chord[0])) {
        uint16_t face = (uint16_t)(default_face & (uint16_t)~pad_modifier_bits());
        if (palette_is_shipped(cfg, palette_action) || face == 0) {
            return 0;
        }
        out->chord[0].buttons = (uint16_t)(face | palette);
        out->chord[1].buttons = 0;
        return 1;
    }
    for (i = 0; i < PAD_CHORD_ALT; i++) {
        uint16_t face;
        if (bind->chord[i].buttons == 0 || pad_chord_is_keep(bind->chord[i])) {
            continue;
        }
        face = (uint16_t)(bind->chord[i].buttons & (uint16_t)~pad_modifier_bits());
        if (face != 0) {
            out->chord[i].buttons = (uint16_t)(face | palette);
        }
    }
    return 1;
}

void pad_effective_format(const PadConfig *cfg, int action, char *out, int out_size) {
    PadBind effective;
    int palette_action = pad_palette_action(action);
    if (!out || out_size <= 0) {
        return;
    }
    out[0] = 0;
    if (!cfg || action < 0 || action >= PAD_ACT_COUNT) {
        return;
    }
    if (pad_chord_is_keep(cfg->bind[action].chord[0])) {
        uint16_t palette = cfg->palette_chords ? pad_palette_buttons(cfg, palette_action) : 0;
        if (palette && !palette_is_shipped(cfg, palette_action)) {
            PadChord lead;
            char text[48];
            lead.buttons = palette;
            pad_chord_format(lead, text, (int)sizeof(text));
            snprintf(out, (size_t)out_size, "%s+Default", text);
            return;
        }
        pad_bind_format(&cfg->bind[action], out, out_size);
        return;
    }
    pad_effective_bind(cfg, action, 0, &effective);
    pad_bind_format(&effective, out, out_size);
}

static int guide_bind(const PadConfig *cfg, const PadBind *defaults, int action, int with_defaults, PadBind *out) {
    uint16_t face = 0;
    if (defaults) {
        face = (uint16_t)(defaults[action].chord[0].buttons & (uint16_t)~pad_modifier_bits());
    }
    if (pad_effective_bind(cfg, action, face, out)) {
        return 1;
    }
    if (!with_defaults || !defaults || !pad_chord_is_keep(cfg->bind[action].chord[0]) ||
        defaults[action].chord[0].buttons == 0) {
        return 0;
    }
    *out = defaults[action];
    return 1;
}

int pad_guide_actions(const PadConfig *cfg, const PadBind *defaults, uint16_t held, const int *buttons, int count,
                      int *out) {
    int found = 0;
    int i;
    if (!cfg || !buttons || !out) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        out[i] = -1;
    }
    if (!cfg->enabled) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        uint16_t bit;
        int action;
        if (buttons[i] < 0 || buttons[i] >= PAD_BTN_COUNT) {
            continue;
        }
        bit = pad_button_bit(buttons[i]);
        if (held & bit) {
            continue;
        }
        for (action = 0; action < PAD_ACT_COUNT && out[i] < 0; action++) {
            PadBind bind;
            int alt;
            if (k_actions[action].tab == TAB_MENU || !guide_bind(cfg, defaults, action, held == 0, &bind)) {
                continue;
            }
            for (alt = 0; alt < PAD_CHORD_ALT; alt++) {
                if (!pad_chord_is_keep(bind.chord[alt]) && bind.chord[alt].buttons == (uint16_t)(held | bit)) {
                    out[i] = action;
                    found++;
                    break;
                }
            }
        }
    }
    return found;
}

static int guided_by_client(int action) {
    return pad_action_pad_slot_count(action) > 0 && action != ACT_MULTI && action != ACT_QUICKCHAT;
}

static int bind_has(const PadBind *bind, uint16_t buttons) {
    int alt;
    for (alt = 0; alt < PAD_CHORD_ALT; alt++) {
        if (!pad_chord_is_keep(bind->chord[alt]) && bind->chord[alt].buttons == buttons) {
            return 1;
        }
    }
    return 0;
}

void pad_guide_singles(const PadConfig *cfg, const PadBind *defaults, const int *buttons, int count, int *out) {
    int i;
    if (!buttons || !out) {
        return;
    }
    for (i = 0; i < count; i++) {
        int action;
        int found = -1;
        int client = 0;
        out[i] = -1;
        if (!cfg || !cfg->enabled || buttons[i] < 0 || buttons[i] >= PAD_BTN_COUNT || buttons[i] == BTN_LT ||
            buttons[i] == BTN_RT) {
            continue;
        }
        for (action = 0; action < PAD_ACT_COUNT && !client; action++) {
            PadBind bind;
            /* A palette only names its button while held, when the client
             * shows its own guides; Interact and Grab only while their
             * prompts are up. */
            if (k_actions[action].tab == TAB_MENU || action == ACT_GUARD || action == ACT_ATTRACT ||
                action == ACT_INTERACT || action == ACT_GRAB || !guide_bind(cfg, defaults, action, 1, &bind) ||
                !bind_has(&bind, pad_button_bit(buttons[i]))) {
                continue;
            }
            if (guided_by_client(action)) {
                client = 1;
            } else if (found < 0) {
                found = action;
            }
        }
        out[i] = client ? -1 : found;
    }
}

int pad_guide_on_button(const PadConfig *cfg, const PadBind *defaults, int action, int button) {
    PadBind bind;
    if (!cfg || action < 0 || action >= PAD_ACT_COUNT || button < 0 || button >= PAD_BTN_COUNT) {
        return 0;
    }
    if (!guide_bind(cfg, defaults, action, 1, &bind)) {
        PadBind fallback;
        if (!pad_chord_is_keep(cfg->bind[action].chord[0]) || !pad_action_fallback(action, &fallback)) {
            return 0;
        }
        bind = fallback;
    }
    return bind_has(&bind, pad_button_bit(button));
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

int pad_action_fallback(int action, PadBind *out) {
    if (action < 0 || action >= PAD_ACT_COUNT || !out) {
        return 0;
    }
    return pad_bind_parse(k_actions[action].fallback, out);
}

typedef struct VocationInfo {
    const char *name;
    const char *key;
    const char *abbrev;
} VocationInfo;

static const VocationInfo k_vocations[PAD_VOC_COUNT + 1] = {
    {"Shared Layout", "", ""},
    {"Fighter", "Fighter", "Fi"},
    {"Seeker", "Seeker", "Se"},
    {"Hunter", "Hunter", "Hu"},
    {"Priest", "Priest", "Pr"},
    {"Shield Sage", "ShieldSage", "Sh"},
    {"Sorcerer", "Sorcerer", "So"},
    {"Warrior", "Warrior", "Wa"},
    {"Element Archer", "ElementArcher", "El"},
    {"Alchemist", "Alchemist", "Al"},
    {"Spirit Lancer", "SpiritLancer", "Sp"},
    {"High Scepter", "HighScepter", "Hi"}
};

typedef struct VocationAction {
    int voc;
    int action;
    const char *label;
} VocationAction;

/* Names come from the client's own key-config descriptions, grouped in the
 * order the client lists them. Every vocation also uses both palettes. */
static const VocationAction k_voc_actions[] = {
    {1, ACT_GUARD, "Guard"},
    {5, ACT_GUARD, "Shield Lock"},
    {2, ACT_GUARD, "Rope Stance"},
    {11, ACT_GUARD, "Will Stance"},
    {8, ACT_GUARD, "Seeker Stance"},
    {5, ACT_ATTRACT, "Attract"},
    {3, ACT_ATTRACT, "Explosive Stance"},
    {8, ACT_ATTRACT, "True Aid Stance"},
    {1, ACT_LINKING_THROW, "Linking Throw"},
    {2, ACT_LINKING_THROW, "Linking Throw"},
    {7, ACT_LINKING_THROW, "Linking Throw"},
    {4, ACT_JOB1, "Holy Aura"},
    {5, ACT_JOB1, "Force Enchantment"},
    {9, ACT_JOB1, "Elixir"},
    {10, ACT_JOB1, "Heal Boost"},
    {11, ACT_JOB1, "Back Leap"},
    {4, ACT_JOB2, "Field Shift"},
    {5, ACT_JOB2, "Force Burst"},
    {10, ACT_JOB2, "Attack Boost"},
    {11, ACT_JOB2, "Ruin Blade"},
    {6, ACT_JOB3, "Back Move"},
    {7, ACT_JOB3, "Brace"},
    {9, ACT_JOB3, "Alchemical Fuga"},
    {10, ACT_JOB3, "Scáth Move"},
    {2, ACT_ROLL, "Forward Roll"},
    {11, ACT_ROLL, "Dodge Counter Slash"},
    {9, ACT_ELIXIR, "Change Elixir"},
    {4, ACT_LOCKON, "Lock-on Mode Switch"},
    {6, ACT_LOCKON, "Lock-on Mode Switch"},
    {2, ACT_SHOOT, "Throw Rope"},
    {3, ACT_SHOOT, "Loose"},
    {8, ACT_SHOOT, "Seeker / True Aid Arrow"},
    {11, ACT_SHOOT, "Will Marker"},
    {3, ACT_RELOAD, "Reload Arrows"},
    {8, ACT_RELOAD, "Magick Eye Transference"},
    {3, ACT_SWITCH_ARROWS, "Switch Arrows"},
    {8, ACT_SWITCH_ARROWS, "Healing Shroud"},
    {3, ACT_KEEN_SIGHT, "Keen Sight"},
    {6, ACT_KEEN_SIGHT, "Chanting"},
    {11, ACT_KEEN_SIGHT, "Lock-on Camera"}
};

#define VOC_ACTION_COUNT ((int)(sizeof(k_voc_actions) / sizeof(k_voc_actions[0])))

const char *pad_voc_name(int voc) {
    if (voc < 0 || voc > PAD_VOC_COUNT) {
        return "";
    }
    return k_vocations[voc].name;
}

const char *pad_voc_key(int voc) {
    if (voc < 1 || voc > PAD_VOC_COUNT) {
        return "";
    }
    return k_vocations[voc].key;
}

const char *pad_voc_abbrev(int voc) {
    if (voc < 1 || voc > PAD_VOC_COUNT) {
        return "";
    }
    return k_vocations[voc].abbrev;
}

int pad_voc_from_key(const char *key) {
    int voc;
    if (!key) {
        return -1;
    }
    for (voc = 1; voc <= PAD_VOC_COUNT; voc++) {
        if (ieq(key, k_vocations[voc].key) || ieq(key, k_vocations[voc].name)) {
            return voc;
        }
    }
    return -1;
}

const char *pad_voc_action_label(int voc, int action) {
    int i;
    if (voc < 1 || voc > PAD_VOC_COUNT || pad_action_tab(action) != TAB_JOB) {
        return NULL;
    }
    for (i = 0; i < VOC_ACTION_COUNT; i++) {
        if (k_voc_actions[i].voc == voc && k_voc_actions[i].action == action) {
            return k_voc_actions[i].label;
        }
    }
    if (action == ACT_GUARD || action == ACT_ATTRACT) {
        return k_actions[action].label;
    }
    return NULL;
}

int pad_voc_job_actions(int voc, int *actions, int max) {
    int count = 0;
    int row;
    for (row = 0; row < pad_tab_action_count(TAB_JOB); row++) {
        int action = pad_tab_action(TAB_JOB, row);
        if (voc != 0 && !pad_voc_action_label(voc, action)) {
            continue;
        }
        if (actions && count < max) {
            actions[count] = action;
        }
        count++;
    }
    return count;
}

static void append_text(char *out, int out_size, int *len, const char *text) {
    while (*text && *len + 1 < out_size) {
        out[(*len)++] = *text++;
    }
    out[*len] = 0;
}

void pad_voc_combined_label(int action, int tagged, char *out, int out_size) {
    int len = 0;
    int i;
    int named = 0;
    if (!out || out_size <= 0) {
        return;
    }
    out[0] = 0;
    if (action == ACT_GUARD || action == ACT_ATTRACT) {
        append_text(out, out_size, &len, k_actions[action].label);
        named = 1;
    }
    for (i = 0; i < VOC_ACTION_COUNT; i++) {
        const VocationAction *entry = &k_voc_actions[i];
        int j;
        int first = 1;
        if (entry->action != action) {
            continue;
        }
        for (j = 0; j < i; j++) {
            if (k_voc_actions[j].action == action && strcmp(k_voc_actions[j].label, entry->label) == 0) {
                first = 0;
                break;
            }
        }
        if (!first) {
            continue;
        }
        if (named) {
            append_text(out, out_size, &len, " ");
        }
        append_text(out, out_size, &len, tagged ? "<COL DAEEF3>(" : "(");
        for (j = i; j < VOC_ACTION_COUNT; j++) {
            if (k_voc_actions[j].action == action && strcmp(k_voc_actions[j].label, entry->label) == 0) {
                if (j != i) {
                    append_text(out, out_size, &len, "/");
                }
                append_text(out, out_size, &len, k_vocations[k_voc_actions[j].voc].abbrev);
            }
        }
        append_text(out, out_size, &len, tagged ? ")</COL> " : ") ");
        append_text(out, out_size, &len, entry->label);
        named = 1;
    }
    if (!named) {
        append_text(out, out_size, &len, k_actions[action].label);
    }
}

const PadBind *pad_profile_bind(const PadConfig *cfg, int voc, int action) {
    if (!cfg || action < 0 || action >= PAD_ACT_COUNT) {
        return NULL;
    }
    if (voc >= 1 && voc <= PAD_VOC_COUNT && cfg->voc_set[voc - 1][action]) {
        return &cfg->voc_bind[voc - 1][action];
    }
    return &cfg->bind[action];
}

int pad_profile_overrides(const PadConfig *cfg, int voc, int action) {
    return cfg && voc >= 1 && voc <= PAD_VOC_COUNT && action >= 0 && action < PAD_ACT_COUNT &&
           cfg->voc_set[voc - 1][action];
}

void pad_profile_set(PadConfig *cfg, int voc, int action, const PadBind *bind) {
    if (!cfg || !bind || action < 0 || action >= PAD_ACT_COUNT) {
        return;
    }
    if (voc >= 1 && voc <= PAD_VOC_COUNT) {
        cfg->voc_set[voc - 1][action] = 1;
        cfg->voc_bind[voc - 1][action] = *bind;
    } else {
        cfg->bind[action] = *bind;
    }
}

void pad_profile_clear(PadConfig *cfg, int voc, int action) {
    if (!cfg || action < 0 || action >= PAD_ACT_COUNT) {
        return;
    }
    if (voc >= 1 && voc <= PAD_VOC_COUNT) {
        cfg->voc_set[voc - 1][action] = 0;
        memset(&cfg->voc_bind[voc - 1][action], 0, sizeof(PadBind));
    } else {
        pad_action_fallback(action, &cfg->bind[action]);
    }
}

void pad_config_for_vocation(const PadConfig *cfg, int voc, PadConfig *out) {
    int action;
    if (!cfg || !out) {
        return;
    }
    if (out != cfg) {
        *out = *cfg;
    }
    if (voc < 1 || voc > PAD_VOC_COUNT) {
        return;
    }
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        if (cfg->voc_set[voc - 1][action]) {
            out->bind[action] = cfg->voc_bind[voc - 1][action];
        }
    }
}
