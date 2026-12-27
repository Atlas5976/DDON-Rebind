#include "actionhud.h"

#include "codepatch.h"
#include "codesig.h"
#include "gamehook.h"
#include "runtime.h"
#include "x86stub.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

#define REFRESH_MS 250u
#define THISCALL __attribute__((thiscall))

typedef uint8_t(THISCALL *PaletteModeFn)(uint32_t player);
typedef void(THISCALL *SetVisibleFn)(uint32_t object, uint8_t visible);
typedef const char *(THISCALL *SkillNameFn)(uint32_t manager, uint32_t job, uint32_t skill);

static void (*g_log)(const char *line);
static int g_installed;
static DWORD g_refreshed;
static int g_ready;
static PadConfig g_cfg;
static PadBind g_defaults[PAD_ACT_COUNT];
static int g_buttons[HUD_GUIDE_COUNT];
static int g_job;

static PaletteModeFn g_palette_mode;
static SetVisibleFn g_set_visible;
static uint32_t g_icon_field[2];
static uint32_t g_skill_palette;
static uint32_t g_skill_active;
static uint32_t g_skill_slot[4];
static uint32_t g_skill_manager;
static SkillNameFn g_skill_name;
static uint32_t g_skill_checked;
static volatile uint32_t g_prompt_hits;

static void log_text(const char *text) {
    if (g_log) {
        g_log(text);
    }
}

static void refresh(void) {
    static const uint32_t guide_masks[HUD_GUIDE_COUNT] = HUD_GUIDE_MASKS;
    KeyMasks masks;
    int action;
    int i;
    DWORD now = GetTickCount();
    if (g_ready && now - g_refreshed < REFRESH_MS) {
        return;
    }
    g_refreshed = now;
    if (!gamehook_copy_masks(&masks) || !gamehook_copy_config(&g_cfg)) {
        g_ready = 0;
        return;
    }
    for (i = 0; i < HUD_GUIDE_COUNT; i++) {
        int button;
        g_buttons[i] = -1;
        for (button = 0; button < PAD_BTN_COUNT; button++) {
            if (masks.button[button] == guide_masks[i]) {
                g_buttons[i] = button;
                break;
            }
        }
    }
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        if (!gamehook_default_bind(action, &g_defaults[action])) {
            memset(&g_defaults[action], 0, sizeof(g_defaults[action]));
        }
    }
    g_job = pad_runtime_job();
    g_ready = 1;
}

/* The name of the skill a custom skill action fires from the active
 * palette, or NULL when the client has none to give. */
static const char *custom_skill_name(uint32_t player, int action) {
    uint32_t palette;
    int32_t active;
    uint32_t skill;
    uint32_t manager;
    const char *name;
    if (!g_skill_name || !player || g_job <= 0 || action < ACT_CUSTOM1 || action > ACT_CUSTOM4) {
        return NULL;
    }
    palette = *(const uint32_t *)(uintptr_t)(player + g_skill_palette);
    if (!palette) {
        return NULL;
    }
    if (palette != g_skill_checked) {
        if (!code_readable(palette, g_skill_active + 4) || !code_readable(palette + g_skill_slot[0], 8) ||
            !code_readable(palette + g_skill_slot[1], 8) || !code_readable(palette + g_skill_slot[2], 8) ||
            !code_readable(palette + g_skill_slot[3], 8)) {
            return NULL;
        }
        g_skill_checked = palette;
    }
    active = *(const int32_t *)(uintptr_t)(palette + g_skill_active);
    if (active < 0 || active > 1) {
        return NULL;
    }
    skill = *(const uint32_t *)(uintptr_t)(palette + g_skill_slot[action - ACT_CUSTOM1] + 4u * (uint32_t)active);
    manager = *(const uint32_t *)(uintptr_t)g_skill_manager;
    if (!skill || !manager) {
        return NULL;
    }
    name = g_skill_name(manager, (uint32_t)g_job, skill);
    return name && name[0] ? name : NULL;
}

static const char *guide_label(int action, uint32_t player) {
    const char *label;
    if (action < 0) {
        return "";
    }
    label = custom_skill_name(player, action);
    if (label) {
        return label;
    }
    label = pad_voc_action_label(g_job, action);
    return label ? label : pad_action_label(action);
}

static int is_trigger(int button) {
    return button == BTN_LT || button == BTN_RT;
}

/* Interact and Grab name their button only while a prompt is up. */
static int contextual(int button) {
    return pad_guide_on_button(&g_cfg, g_defaults, ACT_INTERACT, button) ||
           pad_guide_on_button(&g_cfg, g_defaults, ACT_GRAB, button);
}

static void hide_icon(uint32_t hud, int button) {
    uint32_t icon;
    if (!g_set_visible || !is_trigger(button)) {
        return;
    }
    icon = *(const uint32_t *)(uintptr_t)(hud + g_icon_field[button == BTN_RT]);
    if (icon) {
        g_set_visible(icon, 0);
    }
}

static void hide_icons(uint32_t hud) {
    hide_icon(hud, BTN_LT);
    hide_icon(hud, BTN_RT);
}

/* Runs on the game thread each HUD frame, after the client files its guide
 * text and sets the trigger icons, and before it draws them. */
static void __cdecl guide_frame(uint32_t hud, uint32_t player) {
    const char **text = (const char **)(uintptr_t)(hud + HUD_GUIDE_TEXT);
    int actions[HUD_GUIDE_COUNT];
    int singles[HUD_GUIDE_COUNT];
    PadState now;
    PadState before;
    uint16_t held = 0;
    int palette;
    int i;
    pad_runtime_set_prompt(g_prompt_hits != 0);
    g_prompt_hits = 0;
    refresh();
    if (!g_ready || !g_cfg.enabled) {
        return;
    }
    hide_icons(hud);
    if (pad_runtime_pad_state(&now, &before)) {
        held = (uint16_t)(pad_state_bits(&now, g_cfg.trigger_threshold) & pad_modifier_bits());
    }
    if (held && pad_guide_actions(&g_cfg, g_defaults, held, g_buttons, HUD_GUIDE_COUNT, actions) > 0) {
        for (i = 0; i < HUD_GUIDE_COUNT; i++) {
            if (g_buttons[i] >= 0) {
                text[i] = guide_label(actions[i], player);
            }
        }
        return;
    }
    palette = g_palette_mode && player && g_palette_mode(player);
    if (palette) {
        return;
    }
    pad_guide_actions(&g_cfg, g_defaults, 0, g_buttons, HUD_GUIDE_COUNT, actions);
    pad_guide_singles(&g_cfg, g_defaults, g_buttons, HUD_GUIDE_COUNT, singles);
    for (i = 0; i < HUD_GUIDE_COUNT; i++) {
        int button = g_buttons[i];
        if (is_trigger(button)) {
            text[i] = guide_label(actions[i], player);
        } else if (singles[i] >= 0 && (!contextual(button) || !text[i] || !text[i][0])) {
            text[i] = guide_label(singles[i], player);
        }
    }
}

/* Runs where the client writes High Scepter's stance text into the LB guide;
 * the text goes to whichever buttons the stance is bound to alone. */
static void __cdecl stance_guide(uint32_t hud, const char *stance) {
    const char **text = (const char **)(uintptr_t)(hud + HUD_GUIDE_TEXT);
    int i;
    refresh();
    if (!g_ready || !g_cfg.enabled) {
        text[HUD_GUIDE_LB] = stance;
        return;
    }
    for (i = 0; i < HUD_GUIDE_COUNT; i++) {
        if (g_buttons[i] >= 0 && pad_guide_on_button(&g_cfg, g_defaults, ACT_GUARD, g_buttons[i])) {
            text[i] = stance;
        }
    }
}

static int hook_stance(uintptr_t hit) {
    static const uint8_t save[] = {0x60, 0x50, 0x57};
    static const uint8_t restore[] = {0x83, 0xC4, 0x08, 0x61};
    uintptr_t site = hit + SIG_STANCE_GUIDE_HOOK;
    uint8_t *code = code_stub_space(32);
    X86Stub stub;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 32, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, save, sizeof(save));
    x86_call(&stub, (uint32_t)(uintptr_t)stance_guide);
    x86_bytes(&stub, restore, sizeof(restore));
    x86_jmp(&stub, (uint32_t)(site + SIG_STANCE_GUIDE_HOOK_LEN));
    return code_finish_stub(&stub) && code_patch_jmp(site, SIG_STANCE_GUIDE_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

static int hook_guides(uintptr_t hit) {
    static const uint8_t save[] = {0x60, 0x55, 0x57};
    static const uint8_t restore[] = {0x83, 0xC4, 0x08, 0x61, 0x8B, 0xCD};
    uint32_t original = x86_rel_target((const uint8_t *)(hit + SIG_HUD_GUIDES_CALL), (uint32_t)(hit + SIG_HUD_GUIDES_CALL));
    uint8_t *code = code_stub_space(48);
    X86Stub stub;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 48, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, save, sizeof(save));
    x86_call(&stub, (uint32_t)(uintptr_t)guide_frame);
    x86_bytes(&stub, restore, sizeof(restore));
    x86_call(&stub, original);
    x86_jmp(&stub, (uint32_t)(hit + SIG_HUD_GUIDES_HOOK_LEN));
    return code_finish_stub(&stub) && code_patch_jmp(hit, SIG_HUD_GUIDES_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

static int hook_prompt(uintptr_t hit) {
    static const uint8_t count[] = {0xFF, 0x05};
    uint8_t *code = code_stub_space(32);
    X86Stub stub;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 32, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, count, sizeof(count));
    x86_u32(&stub, (uint32_t)(uintptr_t)&g_prompt_hits);
    x86_bytes(&stub, (const uint8_t *)hit, SIG_TOUCH_PROMPT_HOOK_LEN);
    x86_jmp(&stub, (uint32_t)(hit + SIG_TOUCH_PROMPT_HOOK_LEN));
    return code_finish_stub(&stub) && code_patch_jmp(hit, SIG_TOUCH_PROMPT_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

static void find_prompt(void) {
    uintptr_t hit = 0;
    if (gamehook_find_code(SIG_TOUCH_PROMPT, NULL, NULL, &hit) != 1 || !hook_prompt(hit)) {
        log_text("controller HUD: interact prompt not found, shared buttons do not give way to Interact");
        return;
    }
    log_text("controller HUD: shared buttons give way to Interact prompts");
}

static uint32_t call_target(uintptr_t at) {
    return x86_rel_target((const uint8_t *)at, (uint32_t)at);
}

static void find_icons(void) {
    uintptr_t hit = 0;
    if (gamehook_find_code(SIG_STANCE_GUIDE, NULL, NULL, &hit) != 1 || !hook_stance(hit)) {
        log_text("controller HUD: stance guide not found, High Scepter's stance stays on LB");
    }
    if (gamehook_find_code(SIG_TRIGGER_ICONS, NULL, NULL, &hit) != 1) {
        log_text("controller HUD: trigger icons not found, they stay as the game draws them");
        return;
    }
    g_icon_field[0] = code_read_u32((uint32_t)(hit + SIG_TRIGGER_ICONS_LT));
    g_icon_field[1] = code_read_u32((uint32_t)(hit + SIG_TRIGGER_ICONS_RT));
    g_set_visible = (SetVisibleFn)(uintptr_t)call_target(hit + SIG_TRIGGER_ICONS_SET_VISIBLE);
    if (gamehook_find_code(SIG_PALETTE_MODE, NULL, NULL, &hit) == 1) {
        g_palette_mode = (PaletteModeFn)(uintptr_t)call_target(hit + SIG_PALETTE_MODE_CALL);
    } else {
        log_text("controller HUD: palette check not found, palette guides may show moved actions");
    }
}

static void find_skill_names(void) {
    static const uint32_t slots[4] = SIG_CUSTOM_SKILL_SLOTS;
    uintptr_t hit = 0;
    int i;
    if (gamehook_find_code(SIG_CUSTOM_SKILL, NULL, NULL, &hit) != 1) {
        log_text("controller HUD: custom skill slots not found, custom skills keep their action names");
        return;
    }
    g_skill_palette = code_read_u32((uint32_t)(hit + SIG_CUSTOM_SKILL_PALETTE));
    g_skill_active = code_read_u32((uint32_t)(hit + SIG_CUSTOM_SKILL_ACTIVE));
    for (i = 0; i < 4; i++) {
        g_skill_slot[i] = code_read_u32((uint32_t)(hit + slots[i]));
    }
    if (gamehook_find_code(SIG_SKILL_NAME, NULL, NULL, &hit) != 1) {
        log_text("controller HUD: skill names not found, custom skills keep their action names");
        return;
    }
    g_skill_manager = code_read_u32((uint32_t)(hit + SIG_SKILL_NAME_MANAGER));
    if (!code_readable(g_skill_manager, 4)) {
        return;
    }
    g_skill_name = (SkillNameFn)(uintptr_t)call_target(hit + SIG_SKILL_NAME_CALL);
    log_text("controller HUD: custom skills show the equipped skill");
}

void actionhud_install(void (*log)(const char *line)) {
    uintptr_t hit = 0;
    int matches;
    char line[128];
    g_log = log;
    if (g_installed) {
        return;
    }
    g_installed = 1;
    matches = gamehook_find_code(SIG_HUD_GUIDES, NULL, NULL, &hit);
    if (matches != 1 || !hook_guides(hit)) {
        snprintf(line, sizeof(line), "controller HUD: button guides not found (matches=%d), the HUD keeps the game's text",
                 matches);
        log_text(line);
        return;
    }
    find_icons();
    find_skill_names();
    find_prompt();
    log_text("controller HUD: button guides follow the bindings");
}
