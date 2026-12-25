#include "runtime.h"

#include "config.h"
#include "gamehook.h"
#include "ingamemenu.h"

#include <stdio.h>
#include <string.h>

static HMODULE g_module;
static PadConfig g_cfg;
static PadProfiles g_profiles;
static int g_job;
static FILETIME g_stamp;
static char g_path[MAX_PATH];
static char g_log_path[MAX_PATH];
static CRITICAL_SECTION g_lock;
static int g_ready;
static volatile LONG g_init_state;
static PadState g_pad_now;
static PadState g_pad_before;
static int g_pad_seen;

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

static void apply_live_locked(void) {
    pad_profiles_select(&g_profiles, g_job, &g_cfg);
    gamehook_set_config(&g_cfg);
}

static void note_job_locked(int job) {
    char line[96];
    if (job == g_job) {
        return;
    }
    g_job = job;
    pad_set_vocation(job);
    apply_live_locked();
    if (job >= 1) {
        snprintf(line, sizeof(line), "current vocation %s", pad_vocation_name(job));
    } else {
        snprintf(line, sizeof(line), "current vocation unknown");
    }
    pad_runtime_log(line);
}

void pad_runtime_reload(void) {
    if (!pad_profiles_load(g_path, &g_profiles)) {
        pad_profiles_defaults(&g_profiles);
        pad_profiles_save(g_path, &g_profiles);
    }
    apply_live_locked();
    read_stamp(&g_stamp);
}

void pad_runtime_init(HMODULE module) {
    if (InterlockedCompareExchange(&g_init_state, 1, 0) != 0) {
        while (!g_ready) {
            Sleep(0);
        }
        return;
    }
    InitializeCriticalSection(&g_lock);
    g_module = module;
    config_path();
    gamehook_start(g_log_path);
    pad_runtime_reload();
    ingamemenu_start(g_log_path);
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
    note_job_locked(gamehook_current_job());
    LeaveCriticalSection(&g_lock);
    return &g_cfg;
}

int pad_runtime_bind_action(int action, PadChord chord) {
    PadConfig *target;
    if (!g_ready || action < 0 || action >= PAD_ACT_COUNT || !pad_action_available(action)) {
        return 0;
    }
    EnterCriticalSection(&g_lock);
    note_job_locked(gamehook_current_job());
    if (g_profiles.profiles_enabled && g_job >= 1 && g_job <= PAD_JOB_COUNT && g_profiles.have_job[g_job]) {
        target = &g_profiles.job[g_job];
    } else {
        target = &g_profiles.shared;
    }
    target->bind[action].chord[0] = chord;
    target->bind[action].chord[1].buttons = 0;
    if (!pad_profiles_save(g_path, &g_profiles)) {
        LeaveCriticalSection(&g_lock);
        return 0;
    }
    apply_live_locked();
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

int pad_runtime_job(void) {
    pad_runtime_config();
    return g_job;
}

int pad_runtime_profiles_enabled(void) {
    pad_runtime_config();
    return g_profiles.profiles_enabled;
}

int pad_runtime_set_profiles_enabled(int enabled) {
    if (!g_ready) {
        return 0;
    }
    EnterCriticalSection(&g_lock);
    g_profiles.profiles_enabled = enabled ? 1 : 0;
    if (!pad_profiles_save(g_path, &g_profiles)) {
        LeaveCriticalSection(&g_lock);
        return 0;
    }
    apply_live_locked();
    read_stamp(&g_stamp);
    LeaveCriticalSection(&g_lock);
    return 1;
}

int pad_runtime_job_profile_exists(int job) {
    if (job < 1 || job > PAD_JOB_COUNT) {
        return 0;
    }
    pad_runtime_config();
    return g_profiles.have_job[job];
}

int pad_runtime_create_job_profile(int job) {
    if (!g_ready || job < 1 || job > PAD_JOB_COUNT) {
        return 0;
    }
    EnterCriticalSection(&g_lock);
    note_job_locked(gamehook_current_job());
    g_profiles.job[job] = (job == g_job) ? g_cfg : g_profiles.shared;
    g_profiles.job[job].enabled = g_profiles.shared.enabled;
    g_profiles.job[job].trigger_threshold = g_profiles.shared.trigger_threshold;
    g_profiles.have_job[job] = 1;
    g_profiles.profiles_enabled = 1;
    if (!pad_profiles_save(g_path, &g_profiles)) {
        LeaveCriticalSection(&g_lock);
        return 0;
    }
    apply_live_locked();
    read_stamp(&g_stamp);
    LeaveCriticalSection(&g_lock);
    return 1;
}

int pad_runtime_delete_job_profile(int job) {
    if (!g_ready || job < 1 || job > PAD_JOB_COUNT || !g_profiles.have_job[job]) {
        return 0;
    }
    EnterCriticalSection(&g_lock);
    g_profiles.have_job[job] = 0;
    g_profiles.job[job] = g_profiles.shared;
    if (!pad_profiles_save(g_path, &g_profiles)) {
        LeaveCriticalSection(&g_lock);
        return 0;
    }
    apply_live_locked();
    read_stamp(&g_stamp);
    LeaveCriticalSection(&g_lock);
    return 1;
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

void pad_runtime_apply_state(XINPUT_STATE *state) {
    int visible;
    pad_runtime_config();
    visible = state && !ingamemenu_captures_input();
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
    pad_runtime_config();
    return !ingamemenu_captures_input();
}
