#include "runtime.h"

#include "config.h"
#include "gamehook.h"
#ifdef PADBIND_LITE
#include "ingamemenu.h"
#endif

#include <stdio.h>
#include <string.h>

static HMODULE g_module;
static PadConfig g_cfg;
static FILETIME g_stamp;
static char g_path[MAX_PATH];
static char g_log_path[MAX_PATH];
static CRITICAL_SECTION g_lock;
static int g_ready;
static volatile LONG g_init_state;
static volatile LONG g_standby;
static PadState g_pad_now;
static PadState g_pad_before;
static int g_pad_seen;
static volatile LONG g_job;
static void (*volatile g_poll_hook)(void);
static volatile LONG g_prompt_up;
static volatile DWORD g_prompt_tick;

#define PROMPT_STALE_MS 250u

static void apply_locked(void) {
    static PadConfig merged;
    pad_config_for_vocation(&g_cfg, (int)g_job, &merged);
    gamehook_set_config(&merged);
}

static void config_path(void) {
    char module_path[MAX_PATH];
    char *slash;
    DWORD len = GetModuleFileNameA(g_module, module_path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        lstrcpynA(g_path, "ddo_padbind.ini", MAX_PATH);
        lstrcpynA(g_log_path, "ddo_padbind.log", MAX_PATH);
        return;
    }
    slash = strrchr(module_path, '\\');
    if (!slash) {
        slash = strrchr(module_path, '/');
    }
    if (!slash) {
        lstrcpynA(g_path, "ddo_padbind.ini", MAX_PATH);
        lstrcpynA(g_log_path, "ddo_padbind.log", MAX_PATH);
        return;
    }
    slash[1] = 0;
    lstrcpynA(g_path, module_path, MAX_PATH);
    lstrcatA(g_path, "ddo_padbind.ini");
    lstrcpynA(g_log_path, module_path, MAX_PATH);
    lstrcatA(g_log_path, "ddo_padbind.log");
}

static void read_stamp(FILETIME *stamp) {
    WIN32_FILE_ATTRIBUTE_DATA info;
    memset(stamp, 0, sizeof(*stamp));
    if (GetFileAttributesExA(g_path, GetFileExInfoStandard, &info)) {
        *stamp = info.ftLastWriteTime;
    }
}

void pad_runtime_log(const char *text) {
    FILE *file;
    if (!text || !g_log_path[0]) {
        return;
    }
    file = fopen(g_log_path, "ab");
    if (!file) {
        return;
    }
    fprintf(file, "%s\r\n", text);
    fflush(file);
    fclose(file);
}

/* The full edition is configured only through the game's own menus. */
static int overlay_captures_input(void) {
#ifdef PADBIND_LITE
    return ingamemenu_captures_input();
#else
    return 0;
#endif
}

void pad_runtime_reload(void) {
    PadConfig loaded;
    if (!pad_config_load(g_path, &loaded)) {
        pad_config_defaults(&loaded);
        pad_config_save(g_path, &loaded);
    }
    g_cfg = loaded;
    apply_locked();
    read_stamp(&g_stamp);
}

/* The lite xinput1_3.dll and the full edition's version.dll can both sit in
 * the game folder; only the first copy to start may drive the game. */
static int another_copy_running(void) {
    char name[64];
    HANDLE mutex;
    snprintf(name, sizeof(name), "Local\\DDOPadBind-%lu", (unsigned long)GetCurrentProcessId());
    mutex = CreateMutexA(NULL, FALSE, name);
    return mutex && GetLastError() == ERROR_ALREADY_EXISTS;
}

void pad_runtime_init(HMODULE module) {
    if (InterlockedCompareExchange(&g_init_state, 1, 0) != 0) {
        while (!g_ready && !g_standby) {
            Sleep(0);
        }
        return;
    }
    InitializeCriticalSection(&g_lock);
    g_module = module;
    config_path();
    if (another_copy_running()) {
        char line[MAX_PATH + 96];
        char self[MAX_PATH];
        GetModuleFileNameA(module, self, MAX_PATH);
        snprintf(line, sizeof(line), "%s stays idle: another DDO Pad Bind copy already runs in this game", self);
        pad_runtime_log(line);
        g_standby = 1;
        return;
    }
    gamehook_start(g_log_path);
    pad_runtime_reload();
#ifdef PADBIND_LITE
    ingamemenu_start(g_log_path);
#endif
    g_ready = 1;
}

const PadConfig *pad_runtime_config(void) {
    FILETIME now;
    if (!g_ready) {
        return NULL;
    }
    EnterCriticalSection(&g_lock);
    read_stamp(&now);
    if (CompareFileTime(&now, &g_stamp) != 0) {
        pad_runtime_reload();
    }
    LeaveCriticalSection(&g_lock);
    return &g_cfg;
}

int pad_runtime_bind_action(int action, PadChord chord) {
    if (!g_ready || action < 0 || action >= PAD_ACT_COUNT) {
        return 0;
    }
    EnterCriticalSection(&g_lock);
    g_cfg.bind[action].chord[0] = chord;
    g_cfg.bind[action].chord[1].buttons = 0;
    if (!pad_config_save(g_path, &g_cfg)) {
        LeaveCriticalSection(&g_lock);
        return 0;
    }
    apply_locked();
    read_stamp(&g_stamp);
    {
        char line[96];
        char bind[48];
        pad_chord_format(chord, bind, (int)sizeof(bind));
        snprintf(line, sizeof(line), "%s is now %s", pad_action_label(action), bind);
        pad_runtime_log(line);
    }
    LeaveCriticalSection(&g_lock);
    return 1;
}

int pad_runtime_set_option(int option, int value) {
    if (!g_ready || option < 0 || option >= PAD_OPT_COUNT) {
        return 0;
    }
    EnterCriticalSection(&g_lock);
    pad_option_set(&g_cfg, option, value);
    if (!pad_config_save(g_path, &g_cfg)) {
        LeaveCriticalSection(&g_lock);
        return 0;
    }
    apply_locked();
    read_stamp(&g_stamp);
    {
        char line[96];
        snprintf(line, sizeof(line), "%s is now %s", pad_option_label(option),
                 pad_option_get(&g_cfg, option) ? "On" : "Off");
        pad_runtime_log(line);
    }
    LeaveCriticalSection(&g_lock);
    return 1;
}

int pad_runtime_copy_config(PadConfig *out) {
    if (!g_ready || !out || !pad_runtime_config()) {
        return 0;
    }
    EnterCriticalSection(&g_lock);
    *out = g_cfg;
    LeaveCriticalSection(&g_lock);
    return 1;
}

int pad_runtime_edit(int (*edit)(PadConfig *cfg, void *ctx), void *ctx) {
    static PadConfig next;
    if (!g_ready || !edit || !pad_runtime_config()) {
        return 0;
    }
    EnterCriticalSection(&g_lock);
    next = g_cfg;
    if (!edit(&next, ctx)) {
        LeaveCriticalSection(&g_lock);
        return 0;
    }
    if (!pad_config_save(g_path, &next)) {
        LeaveCriticalSection(&g_lock);
        return 0;
    }
    g_cfg = next;
    apply_locked();
    read_stamp(&g_stamp);
    LeaveCriticalSection(&g_lock);
    return 1;
}

void pad_runtime_set_prompt(int up) {
    g_prompt_tick = GetTickCount();
    g_prompt_up = up ? 1 : 0;
}

int pad_runtime_prompt_up(void) {
    return g_prompt_up && GetTickCount() - g_prompt_tick < PROMPT_STALE_MS;
}

int pad_runtime_job(void) {
    return (int)g_job;
}

void pad_runtime_set_job(int job) {
    char line[64];
    if (job < 0 || job > PAD_VOC_COUNT || InterlockedExchange(&g_job, job) == job || !g_ready) {
        return;
    }
    EnterCriticalSection(&g_lock);
    apply_locked();
    LeaveCriticalSection(&g_lock);
    snprintf(line, sizeof(line), "vocation is now %s", job ? pad_voc_name(job) : "unknown");
    pad_runtime_log(line);
}

static void remember_pad(const XINPUT_STATE *state, int visible) {
    PadState next;
    memset(&next, 0, sizeof(next));
    if (state && visible) {
        next.buttons = state->Gamepad.wButtons;
        next.lt = state->Gamepad.bLeftTrigger;
        next.rt = state->Gamepad.bRightTrigger;
        next.lx = state->Gamepad.sThumbLX;
        next.ly = state->Gamepad.sThumbLY;
        next.rx = state->Gamepad.sThumbRX;
        next.ry = state->Gamepad.sThumbRY;
    }
    if (!g_pad_seen || next.buttons != g_pad_now.buttons || next.lt != g_pad_now.lt || next.rt != g_pad_now.rt) {
        g_pad_before = g_pad_now;
        g_pad_now = next;
        g_pad_seen = 1;
    }
}

void pad_runtime_set_poll_hook(void (*hook)(void)) {
    g_poll_hook = hook;
}

void pad_runtime_apply_state(XINPUT_STATE *state) {
    int visible;
    void (*hook)(void) = g_poll_hook;
    if (!g_ready) {
        return;
    }
    if (hook) {
        hook();
    }
    pad_runtime_config();
    visible = state && !overlay_captures_input();
    remember_pad(state, visible);
    if (!state || visible) {
        return;
    }
    state->Gamepad.wButtons = 0;
    state->Gamepad.bLeftTrigger = 0;
    state->Gamepad.bRightTrigger = 0;
    state->Gamepad.sThumbLX = 0;
    state->Gamepad.sThumbLY = 0;
    state->Gamepad.sThumbRX = 0;
    state->Gamepad.sThumbRY = 0;
}

int pad_runtime_pad_state(PadState *now, PadState *before) {
    if (!now || !before || !g_pad_seen) {
        return 0;
    }
    *now = g_pad_now;
    *before = g_pad_before;
    return 1;
}

int pad_runtime_game_pad(PadState *now, PadState *before, int *threshold) {
    const PadConfig *cfg;
    if (!now || !before || !g_pad_seen) {
        return 0;
    }
    *now = g_pad_now;
    *before = g_pad_before;
    cfg = pad_runtime_config();
    if (threshold) {
        *threshold = cfg ? cfg->trigger_threshold : 30;
    }
    return 1;
}

int pad_runtime_apply_keystroke(XINPUT_KEYSTROKE *keystroke) {
    (void)keystroke;
    if (!g_ready) {
        return 1;
    }
    pad_runtime_config();
    return !overlay_captures_input();
}
