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

static void (*g_log)(const char *line);
static int g_installed;
static DWORD g_refreshed;
static int g_ready;
static PadConfig g_cfg;
static PadBind g_defaults[PAD_ACT_COUNT];
static int g_buttons[HUD_GUIDE_COUNT];
static int g_job;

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

static const char *guide_label(int action) {
    const char *label;
    if (action < 0) {
        return "";
    }
    label = pad_voc_action_label(g_job, action);
    return label ? label : pad_action_label(action);
}

static int is_trigger(int button) {
    return button == BTN_LT || button == BTN_RT;
}

/* Runs on the game thread each HUD frame, after the client files its guide
 * text and before it draws it. */
static void __cdecl guide_frame(uint32_t hud) {
    const char **text = (const char **)(uintptr_t)(hud + HUD_GUIDE_TEXT);
    int actions[HUD_GUIDE_COUNT];
    PadState now;
    PadState before;
    uint16_t held = 0;
    int i;
    refresh();
    if (!g_ready || !g_cfg.enabled) {
        return;
    }
    if (pad_runtime_pad_state(&now, &before)) {
        held = (uint16_t)(pad_state_bits(&now, g_cfg.trigger_threshold) & pad_modifier_bits());
    }
    if (held && pad_guide_actions(&g_cfg, g_defaults, held, g_buttons, HUD_GUIDE_COUNT, actions) > 0) {
        for (i = 0; i < HUD_GUIDE_COUNT; i++) {
            if (g_buttons[i] >= 0) {
                text[i] = guide_label(actions[i]);
            }
        }
        return;
    }
    if (held || !gamehook_trigger_icons_hidden()) {
        return;
    }
    pad_guide_actions(&g_cfg, g_defaults, 0, g_buttons, HUD_GUIDE_COUNT, actions);
    for (i = 0; i < HUD_GUIDE_COUNT; i++) {
        if (is_trigger(g_buttons[i])) {
            text[i] = guide_label(actions[i]);
        }
    }
}

static int hook_guides(uintptr_t hit) {
    static const uint8_t save[] = {0x60, 0x57};
    static const uint8_t restore[] = {0x83, 0xC4, 0x04, 0x61, 0x8B, 0xCD};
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
    log_text("controller HUD: button guides follow the bindings");
}
