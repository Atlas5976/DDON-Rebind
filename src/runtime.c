#include "runtime.h"

#include "config.h"

#include <stdio.h>
#include <string.h>

static HMODULE g_module;
static PadConfig g_cfg;
static FILETIME g_stamp;
static char g_path[MAX_PATH];
static CRITICAL_SECTION g_lock;
static int g_ready;

static void config_path(void) {
    char module_path[MAX_PATH];
    char *slash;
    DWORD len = GetModuleFileNameA(g_module, module_path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        lstrcpynA(g_path, "ddo_padbind.ini", MAX_PATH);
        return;
    }
    slash = strrchr(module_path, '\\');
    if (!slash) {
        lstrcpynA(g_path, "ddo_padbind.ini", MAX_PATH);
        return;
    }
    slash[1] = 0;
    lstrcpynA(g_path, module_path, MAX_PATH);
    lstrcatA(g_path, "ddo_padbind.ini");
}

static void read_stamp(FILETIME *stamp) {
    WIN32_FILE_ATTRIBUTE_DATA info;
    memset(stamp, 0, sizeof(*stamp));
    if (GetFileAttributesExA(g_path, GetFileExInfoStandard, &info)) {
        *stamp = info.ftLastWriteTime;
    }
}

void pad_runtime_reload(void) {
    PadConfig loaded;
    if (!pad_config_load(g_path, &loaded)) {
        pad_config_defaults(&loaded);
        pad_config_save(g_path, &loaded);
    }
    g_cfg = loaded;
    read_stamp(&g_stamp);
}

void pad_runtime_init(HMODULE module) {
    if (g_ready) {
        return;
    }
    InitializeCriticalSection(&g_lock);
    g_module = module;
    config_path();
    pad_runtime_reload();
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

void pad_runtime_apply_state(XINPUT_STATE *state) {
    PadState physical;
    PadState mapped;
    const PadConfig *cfg = pad_runtime_config();
    if (!cfg || !state) {
        return;
    }
    physical.buttons = state->Gamepad.wButtons;
    physical.lt = state->Gamepad.bLeftTrigger;
    physical.rt = state->Gamepad.bRightTrigger;
    physical.lx = state->Gamepad.sThumbLX;
    physical.ly = state->Gamepad.sThumbLY;
    physical.rx = state->Gamepad.sThumbRX;
    physical.ry = state->Gamepad.sThumbRY;
    pad_remap(&physical, &mapped, cfg);
    state->Gamepad.wButtons = mapped.buttons;
    state->Gamepad.bLeftTrigger = mapped.lt;
    state->Gamepad.bRightTrigger = mapped.rt;
    state->Gamepad.sThumbLX = mapped.lx;
    state->Gamepad.sThumbLY = mapped.ly;
    state->Gamepad.sThumbRX = mapped.rx;
    state->Gamepad.sThumbRY = mapped.ry;
}

int pad_runtime_apply_keystroke(XINPUT_KEYSTROKE *keystroke) {
    uint16_t mapped = 0;
    const PadConfig *cfg = pad_runtime_config();
    if (!cfg || !keystroke) {
        return 1;
    }
    pad_remap_keystroke(keystroke->VirtualKey, &mapped, cfg);
    if (mapped == 0) {
        return 0;
    }
    keystroke->VirtualKey = mapped;
    keystroke->Unicode = 0;
    return 1;
}
