#include "runtime.h"

#include <string.h>

typedef DWORD(WINAPI *GetStateFn)(DWORD, XINPUT_STATE *);
typedef DWORD(WINAPI *SetStateFn)(DWORD, XINPUT_VIBRATION *);
typedef DWORD(WINAPI *GetCapsFn)(DWORD, DWORD, XINPUT_CAPABILITIES *);
typedef void(WINAPI *EnableFn)(BOOL);
typedef DWORD(WINAPI *BatteryFn)(DWORD, BYTE, XINPUT_BATTERY_INFORMATION *);
typedef DWORD(WINAPI *KeystrokeFn)(DWORD, DWORD, XINPUT_KEYSTROKE *);
typedef DWORD(WINAPI *DsoundFn)(DWORD, GUID *, GUID *);
typedef DWORD(WINAPI *GuideWaitFn)(DWORD, DWORD, void *);
typedef DWORD(WINAPI *GuideCancelFn)(DWORD);
typedef DWORD(WINAPI *PowerOffFn)(DWORD);

static HMODULE g_self;
static HMODULE g_real;
static GetStateFn g_get_state;
static GetStateFn g_get_state_ex;
static SetStateFn g_set_state;
static GetCapsFn g_get_caps;
static EnableFn g_enable;
static BatteryFn g_battery;
static KeystrokeFn g_keystroke;
static DsoundFn g_dsound;
static GuideWaitFn g_guide_wait;
static GuideCancelFn g_guide_cancel;
static PowerOffFn g_power_off;
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK load_real(PINIT_ONCE once, PVOID param, PVOID *context) {
    char path[MAX_PATH];
    UINT len;
    (void)once;
    (void)param;
    (void)context;

    pad_runtime_init(g_self);

    len = GetSystemDirectoryA(path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH - 16) {
        return TRUE;
    }
    lstrcatA(path, "\\xinput1_3.dll");
    g_real = LoadLibraryA(path);
    if (g_real && g_real == g_self) {
        /* Wine can resolve a system path back to this proxy. Load the builtin instead. */
        FreeLibrary(g_real);
        g_real = NULL;
    }
    if (!g_real) {
        g_real = LoadLibraryA("C:\\windows\\system32\\xinput1_3.dll");
        if (g_real == g_self) {
            FreeLibrary(g_real);
            g_real = NULL;
        }
    }
    if (!g_real) {
        return TRUE;
    }
    g_get_state = (GetStateFn)GetProcAddress(g_real, "XInputGetState");
    g_get_state_ex = (GetStateFn)GetProcAddress(g_real, (LPCSTR)100);
    g_set_state = (SetStateFn)GetProcAddress(g_real, "XInputSetState");
    g_get_caps = (GetCapsFn)GetProcAddress(g_real, "XInputGetCapabilities");
    g_enable = (EnableFn)GetProcAddress(g_real, "XInputEnable");
    g_battery = (BatteryFn)GetProcAddress(g_real, "XInputGetBatteryInformation");
    g_keystroke = (KeystrokeFn)GetProcAddress(g_real, "XInputGetKeystroke");
    g_dsound = (DsoundFn)GetProcAddress(g_real, "XInputGetDSoundAudioDeviceGuids");
    g_guide_wait = (GuideWaitFn)GetProcAddress(g_real, (LPCSTR)101);
    g_guide_cancel = (GuideCancelFn)GetProcAddress(g_real, (LPCSTR)102);
    g_power_off = (PowerOffFn)GetProcAddress(g_real, (LPCSTR)103);
    return TRUE;
}

static void ensure_loaded(void) {
    InitOnceExecuteOnce(&g_once, load_real, NULL, NULL);
}

static DWORD remap_get_state(GetStateFn fn, DWORD index, XINPUT_STATE *state) {
    DWORD result;
    ensure_loaded();
    if (!fn) {
        return ERROR_DEVICE_NOT_CONNECTED;
    }
    result = fn(index, state);
    if (result == ERROR_SUCCESS && state) {
        pad_runtime_apply_state(state);
    }
    return result;
}

DWORD WINAPI XInputGetState(DWORD index, XINPUT_STATE *state) {
    ensure_loaded();
    return remap_get_state(g_get_state, index, state);
}

DWORD WINAPI XInputGetStateEx(DWORD index, XINPUT_STATE *state) {
    ensure_loaded();
    return remap_get_state(g_get_state_ex ? g_get_state_ex : g_get_state, index, state);
}

DWORD WINAPI XInputSetState(DWORD index, XINPUT_VIBRATION *vibration) {
    ensure_loaded();
    if (!g_set_state) {
        return ERROR_DEVICE_NOT_CONNECTED;
    }
    return g_set_state(index, vibration);
}

DWORD WINAPI XInputGetCapabilities(DWORD index, DWORD flags, XINPUT_CAPABILITIES *caps) {
    ensure_loaded();
    if (!g_get_caps) {
        return ERROR_DEVICE_NOT_CONNECTED;
    }
    return g_get_caps(index, flags, caps);
}

void WINAPI XInputEnable(BOOL enable) {
    ensure_loaded();
    if (g_enable) {
        g_enable(enable);
    }
}

DWORD WINAPI XInputGetBatteryInformation(DWORD index, BYTE type, XINPUT_BATTERY_INFORMATION *info) {
    ensure_loaded();
    if (!g_battery) {
        return ERROR_DEVICE_NOT_CONNECTED;
    }
    return g_battery(index, type, info);
}

DWORD WINAPI XInputGetKeystroke(DWORD index, DWORD reserved, XINPUT_KEYSTROKE *keystroke) {
    DWORD result;
    ensure_loaded();
    if (!g_keystroke) {
        return ERROR_DEVICE_NOT_CONNECTED;
    }
    for (;;) {
        result = g_keystroke(index, reserved, keystroke);
        if (result != ERROR_SUCCESS || !keystroke) {
            return result;
        }
        if (pad_runtime_apply_keystroke(keystroke)) {
            return result;
        }
    }
}

DWORD WINAPI XInputGetDSoundAudioDeviceGuids(DWORD index, GUID *render, GUID *capture) {
    ensure_loaded();
    if (!g_dsound) {
        return ERROR_DEVICE_NOT_CONNECTED;
    }
    return g_dsound(index, render, capture);
}

DWORD WINAPI XInputWaitForGuideButton(DWORD index, DWORD flags, void *unknown) {
    ensure_loaded();
    if (!g_guide_wait) {
        return ERROR_CALL_NOT_IMPLEMENTED;
    }
    return g_guide_wait(index, flags, unknown);
}

DWORD WINAPI XInputCancelGuideButtonWait(DWORD index) {
    ensure_loaded();
    if (!g_guide_cancel) {
        return ERROR_CALL_NOT_IMPLEMENTED;
    }
    return g_guide_cancel(index);
}

DWORD WINAPI XInputPowerOffController(DWORD index) {
    ensure_loaded();
    if (!g_power_off) {
        return ERROR_CALL_NOT_IMPLEMENTED;
    }
    return g_power_off(index);
}

static DWORD WINAPI boot_runtime(LPVOID param) {
    (void)param;
    ensure_loaded();
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = instance;
        DisableThreadLibraryCalls(instance);
        CreateThread(NULL, 0, boot_runtime, NULL, 0, NULL);
    }
    return TRUE;
}
