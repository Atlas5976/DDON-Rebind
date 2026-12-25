#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>

#include "config.h"
#include "padbind.h"

#include <stdio.h>
#include <string.h>

#define ID_LIST 1001
#define ID_BIND 1002
#define ID_CLEAR 1003
#define ID_SAVE 1004
#define ID_DEFAULT 1005
#define ID_GAME 1006
#define ID_KEEP 1007
#define ID_STATUS 1008
#define ID_TIMER 1

typedef DWORD(WINAPI *GetStateFn)(DWORD, XINPUT_STATE *);

static HWND g_list;
static HWND g_status;
static PadConfig g_cfg;
static char g_ini_path[MAX_PATH];
static GetStateFn g_get_state;
static int g_binding_action = -1;
static PadState g_prev;
static int g_have_prev;
static int g_status_locked;
static uint16_t g_pending_mods;
static int g_saw_mod;

static void ini_path(void) {
    char module_path[MAX_PATH];
    char *slash;
    GetModuleFileNameA(NULL, module_path, MAX_PATH);
    slash = strrchr(module_path, '\\');
    if (slash) {
        slash[1] = 0;
        lstrcpynA(g_ini_path, module_path, MAX_PATH);
    } else {
        g_ini_path[0] = 0;
    }
    lstrcatA(g_ini_path, "ddo_padbind.ini");
}

static int load_system_xinput(void) {
    char path[MAX_PATH];
    HMODULE dll;
    UINT len = GetSystemDirectoryA(path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH - 16) {
        return 0;
    }
    lstrcatA(path, "\\xinput1_3.dll");
    dll = LoadLibraryA(path);
    if (!dll) {
        len = GetSystemDirectoryA(path, MAX_PATH);
        if (len == 0 || len >= MAX_PATH - 16) {
            return 0;
        }
        lstrcatA(path, "\\xinput1_4.dll");
        dll = LoadLibraryA(path);
    }
    if (!dll) {
        return 0;
    }
    g_get_state = (GetStateFn)GetProcAddress(dll, "XInputGetState");
    return g_get_state != NULL;
}

static int read_pad(PadState *state) {
    XINPUT_STATE raw;
    DWORD result;
    DWORD index;
    if (!g_get_state) {
        return 0;
    }
    for (index = 0; index < 4; index++) {
        memset(&raw, 0, sizeof(raw));
        result = g_get_state(index, &raw);
        if (result == ERROR_SUCCESS) {
            state->buttons = raw.Gamepad.wButtons;
            state->lt = raw.Gamepad.bLeftTrigger;
            state->rt = raw.Gamepad.bRightTrigger;
            state->lx = raw.Gamepad.sThumbLX;
            state->ly = raw.Gamepad.sThumbLY;
            state->rx = raw.Gamepad.sThumbRX;
            state->ry = raw.Gamepad.sThumbRY;
            return 1;
        }
    }
    return 0;
}

static int button_down(const PadState *state, int button) {
    uint16_t mask = pad_xinput_mask(button);
    int threshold = g_cfg.trigger_threshold;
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

static uint16_t held_modifiers(const PadState *state) {
    uint16_t mods = 0;
    int button;
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        if (pad_button_is_modifier(button) && button_down(state, button)) {
            mods |= pad_button_bit(button);
        }
    }
    return mods;
}

static void refresh_list(void) {
    int action;
    int selected = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
    SendMessageA(g_list, LB_RESETCONTENT, 0, 0);
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        char bind[96];
        char line[180];
        pad_bind_format(&g_cfg.bind[action], bind, (int)sizeof(bind));
        wsprintfA(line, "%s  %s    ->    %s", pad_tab_label(pad_action_tab(action)), pad_action_label(action), bind);
        SendMessageA(g_list, LB_ADDSTRING, 0, (LPARAM)line);
    }
    if (selected < 0) {
        selected = 0;
    }
    SendMessageA(g_list, LB_SETCURSEL, selected, 0);
}

static void set_status(const char *text) {
    SetWindowTextA(g_status, text);
    g_status_locked = 1;
}

static void finish_bind(uint16_t buttons) {
    char bind[96];
    char line[180];
    g_cfg.bind[g_binding_action].chord[0].buttons = buttons;
    g_cfg.bind[g_binding_action].chord[1].buttons = 0;
    pad_bind_format(&g_cfg.bind[g_binding_action], bind, (int)sizeof(bind));
    wsprintfA(line, "Bound %s to %s. Save to write ddo_padbind.ini.",
              pad_action_label(g_binding_action), bind);
    g_binding_action = -1;
    g_pending_mods = 0;
    g_saw_mod = 0;
    refresh_list();
    set_status(line);
}

static void poll_binding(void) {
    PadState now;
    int button;
    if (!read_pad(&now)) {
        set_status("No XInput controller detected. Connect an Xbox-compatible pad.");
        g_have_prev = 0;
        return;
    }
    if (!g_have_prev) {
        g_prev = now;
        g_have_prev = 1;
    }
    if (g_binding_action >= 0) {
        uint16_t mods = held_modifiers(&now);
        if (mods) {
            g_pending_mods |= mods;
            g_saw_mod = 1;
        }
        for (button = 0; button < PAD_BTN_COUNT; button++) {
            if (pad_button_is_modifier(button)) {
                continue;
            }
            if (button_down(&now, button) && !button_down(&g_prev, button)) {
                finish_bind((uint16_t)(pad_button_bit(button) | g_pending_mods | mods));
                g_prev = now;
                return;
            }
        }
        if (g_saw_mod && mods == 0) {
            finish_bind(g_pending_mods);
            g_prev = now;
            return;
        }
        set_status("Press a button. Hold LB, RB, LT, RT, LS, or RS first for a combination.");
    } else if (!g_status_locked) {
        SetWindowTextA(g_status, "Select an action, choose Bind, then press a button or a combination.");
    }
    g_prev = now;
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
    case WM_CREATE: {
        HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HWND label = CreateWindowA("STATIC",
            "Each row is one game action. Jump and Confirm can both use A. Hold a shoulder or trigger with a button for a combination.",
            WS_CHILD | WS_VISIBLE, 16, 12, 700, 36, hwnd, NULL, NULL, NULL);
        g_list = CreateWindowA("LISTBOX", NULL,
            WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
            16, 56, 520, 420, hwnd, (HMENU)ID_LIST, NULL, NULL);
        CreateWindowA("BUTTON", "Bind selected", WS_CHILD | WS_VISIBLE, 552, 56, 170, 28, hwnd, (HMENU)ID_BIND, NULL, NULL);
        CreateWindowA("BUTTON", "Unbind selected", WS_CHILD | WS_VISIBLE, 552, 92, 170, 28, hwnd, (HMENU)ID_CLEAR, NULL, NULL);
        CreateWindowA("BUTTON", "Restore game default", WS_CHILD | WS_VISIBLE, 552, 128, 170, 28, hwnd, (HMENU)ID_KEEP, NULL, NULL);
        CreateWindowA("BUTTON", "A jumps and confirms", WS_CHILD | WS_VISIBLE, 552, 176, 170, 28, hwnd, (HMENU)ID_DEFAULT, NULL, NULL);
        CreateWindowA("BUTTON", "Game button layout", WS_CHILD | WS_VISIBLE, 552, 212, 170, 28, hwnd, (HMENU)ID_GAME, NULL, NULL);
        CreateWindowA("BUTTON", "Save bindings", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 552, 260, 170, 32, hwnd, (HMENU)ID_SAVE, NULL, NULL);
        g_status = CreateWindowA("STATIC", "", WS_CHILD | WS_VISIBLE, 16, 488, 700, 36, hwnd, (HMENU)ID_STATUS, NULL, NULL);
        SendMessageA(label, WM_SETFONT, (WPARAM)font, TRUE);
        SendMessageA(g_list, WM_SETFONT, (WPARAM)font, TRUE);
        SendMessageA(g_status, WM_SETFONT, (WPARAM)font, TRUE);
        refresh_list();
        SetTimer(hwnd, ID_TIMER, 30, NULL);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case ID_BIND: {
            int selected = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
            if (selected >= 0) {
                g_binding_action = selected;
                g_have_prev = 0;
                g_pending_mods = 0;
                g_saw_mod = 0;
                g_status_locked = 0;
                set_status("Press a button. Hold LB, RB, LT, RT, LS, or RS first for a combination.");
            }
            return 0;
        }
        case ID_CLEAR: {
            int selected = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
            if (selected >= 0) {
                g_cfg.bind[selected].chord[0].buttons = 0;
                g_cfg.bind[selected].chord[1].buttons = 0;
                refresh_list();
            }
            return 0;
        }
        case ID_KEEP: {
            int selected = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
            if (selected >= 0) {
                g_cfg.bind[selected].chord[0].buttons = PAD_CHORD_KEEP;
                g_cfg.bind[selected].chord[1].buttons = 0;
                refresh_list();
            }
            return 0;
        }
        case ID_DEFAULT:
            pad_config_defaults(&g_cfg);
            refresh_list();
            set_status("A is bound to both Jump and Confirm. Save bindings to apply this in game.");
            return 0;
        case ID_GAME:
            pad_config_game_layout(&g_cfg);
            refresh_list();
            set_status("Confirm is on B and Cancel is on A, matching the game's usual layout.");
            return 0;
        case ID_SAVE:
            if (pad_config_save(g_ini_path, &g_cfg)) {
                set_status("Saved ddo_padbind.ini. The running game reloads it and writes the action tables.");
            } else {
                set_status("Could not write ddo_padbind.ini next to this program.");
            }
            return 0;
        default:
            break;
        }
        break;
    case WM_TIMER:
        poll_binding();
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, ID_TIMER);
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR cmd, int show) {
    WNDCLASSA wc;
    HWND hwnd;
    MSG msg;
    (void)prev;
    (void)cmd;

    ini_path();
    if (!pad_config_load(g_ini_path, &g_cfg)) {
        pad_config_defaults(&g_cfg);
    }
    if (!load_system_xinput()) {
        MessageBoxA(NULL, "Windows XInput could not be loaded.", "DDO Pad Bind", MB_ICONERROR);
        return 1;
    }

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "DDOPadBindWindow";
    RegisterClassA(&wc);

    hwnd = CreateWindowA("DDOPadBindWindow", "DDO Pad Bind",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 760, 580, NULL, NULL, instance, NULL);
    ShowWindow(hwnd, show);

    while (GetMessageA(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return 0;
}
