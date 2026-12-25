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

static int g_vocation;

static const char *const k_vocation_names[PAD_JOB_COUNT + 1] = {
    "",
    "Fighter",
    "Seeker",
    "Hunter",
    "Priest",
    "Shield Sage",
    "Sorcerer",
    "Warrior",
    "Element Archer",
    "Alchemist",
    "Spirit Lancer",
    "High Scepter"
};

static const char *const k_vocation_sections[PAD_JOB_COUNT + 1] = {
    "",
    "Job.Fighter",
    "Job.Seeker",
    "Job.Hunter",
    "Job.Priest",
    "Job.ShieldSage",
    "Job.Sorcerer",
    "Job.Warrior",
    "Job.ElementArcher",
    "Job.Alchemist",
    "Job.SpiritLancer",
    "Job.HighScepter"
};

#define JOB_TAB_ACTIONS 16

static const char *const k_job_action_generic[JOB_TAB_ACTIONS] = {
    "Job action 1",  "Job action 2",  "Job action 3",  "Job action 4",
    "Job action 5",  "Job action 6",  "Job action 7",  "Job action 8",
    "Job action 9",  "Job action 10", "Job action 11", "Job action 12",
    "Job action 13", "Job action 14", "Job action 15", "Job action 16"
};

/* Controller job-tab slots, in menu order. An empty name means that vocation has no action there. */
static const char *const k_job_action_labels[PAD_JOB_COUNT + 1][JOB_TAB_ACTIONS] = {
    {"", "", "", "", "", "", "", "", "", "", "", "", "", "", "", ""},
    {"Guard", "", "Linking Throw", "", "", "", "", "", "", "Lock-on", "", "", "", "", "", ""},
    {"Rope Stance", "", "Linking Throw", "", "", "", "Forward Roll", "Throw Rope", "", "Lock-on", "", "", "", "", "", ""},
    {"", "Explosive Stance", "", "", "", "", "", "", "", "Lock-on", "Aim", "Shoot", "Change stance", "Reload", "Switch Arrows", "Keen Sight"},
    {"", "", "", "Holy Aura", "Field Shift", "", "", "", "", "Lock-on", "", "", "", "", "", ""},
    {"Shield Lock", "Attract", "", "Force Enchantment", "Force Burst", "", "", "", "", "Lock-on", "", "", "", "", "", ""},
    {"", "", "", "", "", "Back Move", "", "", "", "Lock-on", "", "", "", "", "", "Chanting"},
    {"", "", "Linking Throw", "", "", "Brace", "", "", "", "Lock-on", "", "", "", "", "", ""},
    {"Seeker Stance", "True Aid Stance", "", "", "", "", "", "", "", "Lock-on", "Aim", "Shoot", "Change stance", "Magick Eye Transference", "Healing Shroud", ""},
    {"", "", "", "Elixir", "", "Alchemical Fuga", "", "", "Change Elixir", "Lock-on", "", "", "", "", "", ""},
    {"", "", "", "Heal Boost", "", "Scath Move", "", "", "Attack Boost", "Lock-on", "", "", "", "", "", ""},
    {"Will Stance", "", "", "Back Leap", "", "", "Dodge Counter Slash", "", "", "Lock-on", "", "", "", "", "", ""}
};

static const char *const k_job_action_hints[PAD_JOB_COUNT + 1][JOB_TAB_ACTIONS] = {
    {"", "", "", "", "", "", "", "", "", "", "", "", "", "", "", ""},
    {"Raises your guard.", "", "Launches a nearby ally toward a higher spot or a large enemy.", "", "", "", "", "", "",
     "Turns lock-on targeting on or off.", "", "", "", "", "", ""},
    {"Enters the rope stance.", "", "Launches a nearby ally toward a higher spot or a large enemy.", "", "", "",
     "Rolls your character forward.", "Throws the rope toward the spot you are aiming at.", "",
     "Turns lock-on targeting on or off.", "", "", "", "", "", ""},
    {"", "Enters the explosive arrow stance.", "", "", "", "", "", "", "", "Turns lock-on targeting on or off.",
     "Aims the bow.", "Fires the shot while you are aiming.", "Switches the bow to its other aiming stance.",
     "Reloads arrows, and a timed press during the reload can speed it up.", "Cycles through the arrow types you have equipped.",
     "Enters keen sight while you are aiming."},
    {"", "", "", "Releases a holy aura around you, and a second press cancels it.", "Transfers your active magick aura to an ally.",
     "", "", "", "", "Turns lock-on targeting on or off.", "", "", "", "", "", ""},
    {"Locks the shield in place.", "Draws enemy attention onto you.", "",
     "Spends one force bar to enchant nearby allies with the selected element.",
     "Fires a ball of the selected element and spends one force bar.", "", "", "", "", "Turns lock-on targeting on or off.",
     "", "", "", "", "", ""},
    {"", "", "", "", "", "Dodges quickly backward.", "", "", "", "Turns lock-on targeting on or off.", "", "", "", "", "",
     "Switches a chant into glyph input."},
    {"", "", "Launches a nearby ally toward a higher spot or a large enemy.", "", "",
     "Braces against an enemy attack and builds the revenge gauge.", "", "", "", "Turns lock-on targeting on or off.",
     "", "", "", "", "", ""},
    {"Enters Seeker Stance.", "Enters True Aid Stance.", "", "", "", "", "", "", "", "Turns lock-on targeting on or off.",
     "Aims the magick bow.", "Fires the shot while you are aiming.", "Switches the magick bow to its other stance.",
     "Switches magick arrow targeting between single-lock and multi-lock.", "Heals your wounds.", ""},
    {"", "", "", "Unleashes the elixir you have ready.", "",
     "Propels you backward with an alchemical burst that can explode on contact.", "", "", "Switches the elixir you have ready.",
     "Turns lock-on targeting on or off.", "", "", "", "", "", ""},
    {"", "", "", "Starts Heal Boost, or cancels the boost that is already running.", "",
     "Ducks out of an enemy attack and can build the spirit gauge.", "", "",
     "Starts Attack Boost, or cancels the boost that is already running.", "Turns lock-on targeting on or off.",
     "", "", "", "", "", ""},
    {"Enters Will Stance.", "", "", "Leaps away from a nearby enemy and spends one magick gauge.", "", "",
     "Counters after a dodge.", "", "", "Turns lock-on targeting on or off.", "", "", "", "", "", ""}
};

static const char *const k_option_labels[PAD_OPTION_COUNT] = {
    "Current vocation",
    "Job profiles",
    "Fighter profile",
    "Seeker profile",
    "Hunter profile",
    "Priest profile",
    "Shield Sage profile",
    "Sorcerer profile",
    "Warrior profile",
    "Element Archer profile",
    "Alchemist profile",
    "Spirit Lancer profile",
    "High Scepter profile"
};

static const char *const k_option_hints[PAD_OPTION_COUNT] = {
    "Shows the vocation the game is using right now.",
    "Turns job profiles on or off, and a vocation change then loads that vocation's saved bindings.",
    "Creates a Fighter binding profile, and X removes it.",
    "Creates a Seeker binding profile, and X removes it.",
    "Creates a Hunter binding profile, and X removes it.",
    "Creates a Priest binding profile, and X removes it.",
    "Creates a Shield Sage binding profile, and X removes it.",
    "Creates a Sorcerer binding profile, and X removes it.",
    "Creates a Warrior binding profile, and X removes it.",
    "Creates an Element Archer binding profile, and X removes it.",
    "Creates an Alchemist binding profile, and X removes it.",
    "Creates a Spirit Lancer binding profile, and X removes it.",
    "Creates a High Scepter binding profile, and X removes it."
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
    {"Guard", "Guard / weapon stance", 0x0A, -1, -1, TAB_JOB, "LB"},
    {"Attract", "Attract", 0x09, -1, -1, TAB_JOB, "Default"},
    {"LinkingThrow", "Linking throw", 0x19, -1, -1, TAB_JOB, "Default"},
    {"JobAction1", "Job action 1", 0x04, -1, -1, TAB_JOB, "Default"},
    {"JobAction2", "Job action 2", 0x05, -1, -1, TAB_JOB, "Default"},
    {"JobAction3", "Job action 3", 0x18, -1, -1, TAB_JOB, "Default"},
    {"Roll", "Forward roll", 0x58, -1, -1, TAB_JOB, "Default"},
    {"ThrowRope", "Throw rope", 0x5A, -1, -1, TAB_JOB, "Default"},
    {"ElixirChange", "Change elixir", 0x59, -1, -1, TAB_JOB, "Default"},
    {"LockOn", "Lock-on mode", 0x1B, -1, 0x23, TAB_JOB, "RS"},
    {"Aim", "Aim", 0x16, -1, -1, TAB_JOB, "Default"},
    {"Shoot", "Shoot", 0x14, -1, 0x2A, TAB_JOB, "Default"},
    {"ChangeStance", "Change stance", 0x5C, -1, -1, TAB_JOB, "Default"},
    {"Reload", "Reload", 0x57, -1, -1, TAB_JOB, "Default"},
    {"SwitchArrows", "Switch arrows", 0x56, -1, -1, TAB_JOB, "Default"},
    {"KeenSight", "Keen sight / chant", 0x12, -1, -1, TAB_JOB, "Default"},
    {"CameraReset", "Camera reset", 0x0B, 0x52, 0x28, TAB_TOOLS, "RS"},
    {"Chat", "Chat", 0x39, 0x50, 0x38, TAB_TOOLS, "Back"},
    {"Minimap", "Activate mini-map", 0x69, -1, -1, TAB_TOOLS, "Default"},
    {"MinimapScale", "Mini-map scale", 0x6A, -1, -1, TAB_TOOLS, "Default"},
    {"MinimapLock", "Mini-map lock", 0x6B, -1, -1, TAB_TOOLS, "Default"},
    {"MinimapMarker", "Mini-map marker", 0x6C, -1, -1, TAB_TOOLS, "Default"},
    {"MapCursor", "Map cursor speed", 0x6D, -1, -1, TAB_TOOLS, "Default"},
    {"MultiShortcut", "Multi shortcut", 0x37, -1, 0x35, TAB_TOOLS, "LT"},
    {"QuickChat", "Simple communication", 0x38, -1, 0x36, TAB_TOOLS, "RT"},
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

static int job_tab_slot(int action) {
    if (action < ACT_GUARD || action > ACT_KEEN_SIGHT) {
        return -1;
    }
    return action - ACT_GUARD;
}

const char *pad_action_label(int action) {
    int slot = job_tab_slot(action);
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return "";
    }
    if (slot >= 0) {
        if (g_vocation >= 1 && g_vocation <= PAD_JOB_COUNT && k_job_action_labels[g_vocation][slot][0]) {
            return k_job_action_labels[g_vocation][slot];
        }
        return k_job_action_generic[slot];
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
        "Uses your job's second normal skill.",
        "Uses your job's third normal skill, on jobs that have one.",
        "Uses your job's fourth normal skill, on jobs that have one.",
        "Uses the custom skill in slot 1.",
        "Uses the custom skill in slot 2.",
        "Uses the custom skill in slot 3.",
        "Uses the custom skill in slot 4.",
        "Supplies the extra press some custom skills ask for after they start.",
        "Switches between the main and sub custom-skill palettes.",
        "Shakes the enemy while you are clinging to it.",
        "Raises your guard, or enters the weapon stance for your current job.",
        "Draws enemy attention onto you.",
        "Launches a nearby ally toward a higher spot or a large enemy.",
        "Uses the first job action for your current vocation.",
        "Uses the second job action for your current vocation.",
        "Uses the third job action for your current vocation.",
        "Rolls your character forward.",
        "Throws the rope toward the spot you are aiming at.",
        "Switches the elixir you have ready.",
        "Turns lock-on targeting on or off.",
        "Aims the bow.",
        "Fires the shot while you are aiming.",
        "Switches the bow to its other aiming stance.",
        "Reloads arrows, and a timed press during the reload can speed it up.",
        "Cycles through the arrow types you have equipped.",
        "Enters keen sight while you are aiming.",
        "Moves the camera back behind your character.",
        "Opens chat, or closes chat when it is already open.",
        "Shows or hides the mini-map.",
        "Changes the mini-map to its other scale.",
        "Locks or unlocks the mini-map orientation.",
        "Places a marker on the map, or clears the marker already there.",
        "Moves the map cursor faster while this button is held.",
        "Hold this to open the shortcut palette, then choose a registered item or menu.",
        "Hold this to open the simple communication palette.",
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
    int slot;
    if (action < 0 || action >= PAD_ACT_COUNT) {
        return "";
    }
    slot = job_tab_slot(action);
    if (slot >= 0) {
        if (g_vocation >= 1 && g_vocation <= PAD_JOB_COUNT) {
            if (k_job_action_hints[g_vocation][slot][0]) {
                return k_job_action_hints[g_vocation][slot];
            }
            return "Your current vocation has no action on this row.";
        }
        return "Uses this job action on the controller.";
    }
    return hints[action];
}

void pad_set_vocation(int job) {
    if (job < 1 || job > PAD_JOB_COUNT) {
        g_vocation = 0;
        return;
    }
    g_vocation = job;
}

int pad_vocation(void) {
    return g_vocation;
}

const char *pad_vocation_name(int job) {
    if (job < 1 || job > PAD_JOB_COUNT) {
        return "";
    }
    return k_vocation_names[job];
}

const char *pad_vocation_section(int job) {
    if (job < 1 || job > PAD_JOB_COUNT) {
        return "";
    }
    return k_vocation_sections[job];
}

int pad_vocation_from_section(const char *section) {
    int job;
    if (!section) {
        return 0;
    }
    for (job = 1; job <= PAD_JOB_COUNT; job++) {
        if (ieq(section, k_vocation_sections[job])) {
            return job;
        }
    }
    return 0;
}

int pad_action_available(int action) {
    int slot = job_tab_slot(action);
    if (slot < 0 || g_vocation < 1 || g_vocation > PAD_JOB_COUNT) {
        return 1;
    }
    return k_job_action_labels[g_vocation][slot][0] != 0;
}

int pad_tab_is_options(int tab) {
    return tab == PAD_TAB_OPTIONS;
}

int pad_option_count(void) {
    return PAD_OPTION_COUNT;
}

const char *pad_option_label(int row) {
    if (row < 0 || row >= PAD_OPTION_COUNT) {
        return "";
    }
    return k_option_labels[row];
}

const char *pad_option_hint(int row) {
    if (row < 0 || row >= PAD_OPTION_COUNT) {
        return "";
    }
    return k_option_hints[row];
}

int pad_option_job(int row) {
    if (row < 2 || row >= PAD_OPTION_COUNT) {
        return 0;
    }
    return row - 1;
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
