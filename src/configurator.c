#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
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
#define ID_SWAP_AB 1006
#define ID_SWAP_SHOULDERS 1007
#define ID_STATUS 1008
#define ID_INVERT_MX 1010
#define ID_INVERT_MY 1011
#define ID_INVERT_CX 1012
#define ID_INVERT_CY 1013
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

static void refresh_list(void) {
    int action;
    int selected = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
    SendMessageA(g_list, LB_RESETCONTENT, 0, 0);
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        char line[160];
        wsprintfA(line, "%s    ->    %s", pad_action_label(action), pad_source_label(g_cfg.bind[action]));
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

static int newly_pressed_source(const PadState *now, const PadState *prev, int axis_action) {
    int source;
    PadConfig probe = g_cfg;
    for (source = SRC_A; source < PAD_SRC_COUNT; source++) {
        int now_down;
        int prev_down;
        if (axis_action && !pad_source_is_axis(source)) {
            continue;
        }
        if (!axis_action && pad_source_is_axis(source)) {
            continue;
        }
        now_down = pad_source_down(now, source, &probe);
        prev_down = pad_source_down(prev, source, &probe);
        if (now_down && !prev_down) {
            return source;
        }
    }
    return SRC_NONE;
}

static void poll_binding(void) {
    PadState now;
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
        int source = newly_pressed_source(&now, &g_prev, pad_action_is_axis(g_binding_action));
        char line[160];
        if (source != SRC_NONE) {
            g_cfg.bind[g_binding_action] = source;
            wsprintfA(line, "Bound %s to %s. Save to write ddo_padbind.ini.",
                      pad_action_label(g_binding_action), pad_source_label(source));
            g_binding_action = -1;
            refresh_list();
            set_status(line);
        } else if (pad_action_is_axis(g_binding_action)) {
            set_status("Move the stick you want to use for this axis.");
        } else {
            set_status("Press the button or pull the trigger you want to use.");
        }
    } else if (!g_status_locked) {
        SetWindowTextA(g_status, "Select an action, choose Bind, then press the control you want.");
    }
    g_prev = now;
}

static void apply_preset_swap_ab(void) {
    g_cfg.bind[ACT_JUMP] = SRC_B;
    g_cfg.bind[ACT_INTERACT] = SRC_A;
}

static void apply_preset_shoulders(void) {
    g_cfg.bind[ACT_GUARD] = SRC_LT;
    g_cfg.bind[ACT_MULTI] = SRC_LB;
    g_cfg.bind[ACT_SKILLMOD] = SRC_RT;
    g_cfg.bind[ACT_QUICKCHAT] = SRC_RB;
}

static void sync_invert_boxes(HWND hwnd) {
    CheckDlgButton(hwnd, ID_INVERT_MX, g_cfg.invert[0] ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd, ID_INVERT_MY, g_cfg.invert[1] ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd, ID_INVERT_CX, g_cfg.invert[2] ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd, ID_INVERT_CY, g_cfg.invert[3] ? BST_CHECKED : BST_UNCHECKED);
}

static void read_invert_boxes(HWND hwnd) {
    g_cfg.invert[0] = IsDlgButtonChecked(hwnd, ID_INVERT_MX) == BST_CHECKED;
    g_cfg.invert[1] = IsDlgButtonChecked(hwnd, ID_INVERT_MY) == BST_CHECKED;
    g_cfg.invert[2] = IsDlgButtonChecked(hwnd, ID_INVERT_CX) == BST_CHECKED;
    g_cfg.invert[3] = IsDlgButtonChecked(hwnd, ID_INVERT_CY) == BST_CHECKED;
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
    case WM_CREATE: {
        HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HWND label = CreateWindowA("STATIC",
            "Dragon's Dogma Online reads a fixed controller layout. Bind each action to the control you want to press.",
            WS_CHILD | WS_VISIBLE, 16, 12, 680, 32, hwnd, NULL, NULL, NULL);
        g_list = CreateWindowA("LISTBOX", NULL,
            WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
            16, 52, 500, 360, hwnd, (HMENU)ID_LIST, NULL, NULL);
        CreateWindowA("BUTTON", "Bind selected", WS_CHILD | WS_VISIBLE, 532, 52, 160, 28, hwnd, (HMENU)ID_BIND, NULL, NULL);
        CreateWindowA("BUTTON", "Unbind selected", WS_CHILD | WS_VISIBLE, 532, 88, 160, 28, hwnd, (HMENU)ID_CLEAR, NULL, NULL);
        CreateWindowA("BUTTON", "Default layout", WS_CHILD | WS_VISIBLE, 532, 136, 160, 28, hwnd, (HMENU)ID_DEFAULT, NULL, NULL);
        CreateWindowA("BUTTON", "Swap A and B", WS_CHILD | WS_VISIBLE, 532, 172, 160, 28, hwnd, (HMENU)ID_SWAP_AB, NULL, NULL);
        CreateWindowA("BUTTON", "Swap shoulders / triggers", WS_CHILD | WS_VISIBLE, 532, 208, 160, 28, hwnd, (HMENU)ID_SWAP_SHOULDERS, NULL, NULL);
        CreateWindowA("BUTTON", "Save bindings", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 532, 256, 160, 32, hwnd, (HMENU)ID_SAVE, NULL, NULL);
        CreateWindowA("BUTTON", "Invert move X", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 16, 424, 140, 22, hwnd, (HMENU)ID_INVERT_MX, NULL, NULL);
        CreateWindowA("BUTTON", "Invert move Y", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 170, 424, 140, 22, hwnd, (HMENU)ID_INVERT_MY, NULL, NULL);
        CreateWindowA("BUTTON", "Invert camera X", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 324, 424, 150, 22, hwnd, (HMENU)ID_INVERT_CX, NULL, NULL);
        CreateWindowA("BUTTON", "Invert camera Y", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 490, 424, 150, 22, hwnd, (HMENU)ID_INVERT_CY, NULL, NULL);
        g_status = CreateWindowA("STATIC", "", WS_CHILD | WS_VISIBLE, 16, 460, 680, 36, hwnd, (HMENU)ID_STATUS, NULL, NULL);
        SendMessageA(label, WM_SETFONT, (WPARAM)font, TRUE);
        SendMessageA(g_list, WM_SETFONT, (WPARAM)font, TRUE);
        SendMessageA(g_status, WM_SETFONT, (WPARAM)font, TRUE);
        refresh_list();
        sync_invert_boxes(hwnd);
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
                g_status_locked = 0;
                set_status(pad_action_is_axis(selected)
                    ? "Move the stick you want to use for this axis."
                    : "Press the button or pull the trigger you want to use.");
            }
            return 0;
        }
        case ID_CLEAR: {
            int selected = (int)SendMessageA(g_list, LB_GETCURSEL, 0, 0);
            if (selected >= 0) {
                g_cfg.bind[selected] = SRC_NONE;
                refresh_list();
            }
            return 0;
        }
        case ID_DEFAULT:
            pad_config_defaults(&g_cfg);
            sync_invert_boxes(hwnd);
            refresh_list();
            set_status("Restored the game's default controller layout.");
            return 0;
        case ID_SWAP_AB:
            apply_preset_swap_ab();
            refresh_list();
            set_status("A and B are swapped. Save bindings to apply this in game.");
            return 0;
        case ID_SWAP_SHOULDERS:
            apply_preset_shoulders();
            refresh_list();
            set_status("Shoulders and triggers are swapped. Save bindings to apply this in game.");
            return 0;
        case ID_SAVE:
            read_invert_boxes(hwnd);
            if (pad_config_save(g_ini_path, &g_cfg)) {
                set_status("Saved ddo_padbind.ini. The running game reloads it on the next controller poll.");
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
        CW_USEDEFAULT, CW_USEDEFAULT, 730, 550, NULL, NULL, instance, NULL);
    ShowWindow(hwnd, show);

    while (GetMessageA(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return 0;
}
