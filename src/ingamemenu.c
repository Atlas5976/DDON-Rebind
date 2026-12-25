#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define DIRECTINPUT_VERSION 0x0800

#include "ingamemenu.h"

#include "capture.h"
#include "config.h"
#include "runtime.h"

#include <d3d9.h>
#include <dinput.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MENU_ROWS 11
#define PANEL_W 760
#define PANEL_H 560
#define TOOLTIP_W 360
#define TOOLTIP_H 92
#define ROW_TOP 116
#define ROW_STEP 32
#define MENU_HELP "LB/RB switch tabs. Confirm binds. X sets None. Y sets Default. Cancel closes."
#define OPTIONS_HELP "LB/RB switch tabs. Confirm changes the option. X removes a profile. Cancel closes."

typedef HRESULT(WINAPI *EndSceneFn)(IDirect3DDevice9 *);
typedef HRESULT(WINAPI *PresentFn)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND, const RGNDATA *);
typedef HRESULT(WINAPI *ResetFn)(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *);
typedef HRESULT(WINAPI *D3DCreateDeviceFn)(IDirect3D9 *, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS *,
                                           IDirect3DDevice9 **);
typedef HRESULT(WINAPI *DirectInput8CreateFn)(HINSTANCE, DWORD, REFIID, LPVOID *, LPUNKNOWN);
typedef HRESULT(WINAPI *CreateDeviceFn)(IDirectInput8 *, REFGUID, IDirectInputDevice8 **, LPUNKNOWN);
typedef HRESULT(WINAPI *GetDeviceStateFn)(IDirectInputDevice8 *, DWORD, LPVOID);
typedef HRESULT(WINAPI *GetDeviceDataFn)(IDirectInputDevice8 *, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
typedef DWORD(WINAPI *GetStateFn)(DWORD, XINPUT_STATE *);

typedef struct MenuView {
    int visible;
    int list_open;
    int focused;
    int listening;
    int selected;
    int scroll;
    int tab;
    int pad_connected;
    uint32_t remain_ms;
    uint16_t held;
    char status[160];
    char binds[PAD_ACT_COUNT][48];
} MenuView;

static CRITICAL_SECTION g_lock;
static int g_lock_ready;
static volatile LONG g_capture_input;
static int g_started;
static char g_log_path[MAX_PATH];
static MenuView g_view;
static int g_selected;
static int g_scroll;
static int g_tab;
static int g_list_open;
static int g_focused;
static int g_listening_action = -1;
static PadCapture g_capture;
static PadState g_prev;
static int g_have_prev;
static DWORD g_repeat_tick;
static int g_logged_draw;
static HWND g_game_window;

static EndSceneFn g_end_scene;
static PresentFn g_present;
static ResetFn g_reset;
static D3DCreateDeviceFn g_d3d_create_device;
static IDirect3DTexture9 *g_texture;
static IDirect3DTexture9 *g_tooltip_texture;
static IDirect3DDevice9 *g_texture_device;
static int g_draw_ready;
static int g_drew_frame;
static int g_logged_d3d_fail;
static int g_logged_texture_fail;

static DirectInput8CreateFn g_dinput_create;
static CreateDeviceFn g_create_device;
static GetDeviceStateFn g_get_device_state;
static GetDeviceDataFn g_get_device_data;

static GetStateFn g_get_state;
static HMODULE g_xinput;

static int g_insert_was;
static int g_chord_was;
static int g_escape_was;

static void log_line(const char *text) {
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

static int read_pad(PadState *state);

static int chord_opens_menu(const PadState *pad) {
    return pad && (pad->buttons & XINPUT_GAMEPAD_BACK) && (pad->buttons & XINPUT_GAMEPAD_RIGHT_THUMB);
}

int ingamemenu_captures_input(void) {
    PadState pad;
    if (g_capture_input) {
        return 1;
    }
    return read_pad(&pad) && chord_opens_menu(&pad);
}

static int load_xinput(void) {
    char path[MAX_PATH];
    UINT len;
    if (g_get_state) {
        return 1;
    }
    len = GetSystemDirectoryA(path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH - 16) {
        return 0;
    }
    lstrcatA(path, "\\xinput1_3.dll");
    g_xinput = LoadLibraryA(path);
    if (!g_xinput) {
        g_xinput = LoadLibraryA("xinput1_4.dll");
    }
    if (!g_xinput) {
        return 0;
    }
    g_get_state = (GetStateFn)GetProcAddress(g_xinput, "XInputGetState");
    if (!g_get_state) {
        g_get_state = (GetStateFn)GetProcAddress(g_xinput, (LPCSTR)2);
    }
    return g_get_state != NULL;
}

static int read_pad(PadState *state) {
    DWORD index;
    if (!load_xinput()) {
        return 0;
    }
    for (index = 0; index < 4; index++) {
        XINPUT_STATE raw;
        memset(&raw, 0, sizeof(raw));
        if (g_get_state(index, &raw) != ERROR_SUCCESS) {
            continue;
        }
        state->buttons = raw.Gamepad.wButtons;
        state->lt = raw.Gamepad.bLeftTrigger;
        state->rt = raw.Gamepad.bRightTrigger;
        state->lx = raw.Gamepad.sThumbLX;
        state->ly = raw.Gamepad.sThumbLY;
        state->rx = raw.Gamepad.sThumbRX;
        state->ry = raw.Gamepad.sThumbRY;
        return 1;
    }
    return 0;
}

static int bind_is_down(const PadConfig *cfg, int action, int fallback_button, const PadState *state) {
    if (!cfg || !state) {
        return 0;
    }
    if (pad_chord_is_keep(cfg->bind[action].chord[0])) {
        PadChord chord;
        chord.buttons = pad_button_bit(fallback_button);
        return pad_chord_down(chord, state, cfg->trigger_threshold);
    }
    return pad_bind_down(&cfg->bind[action], state, cfg->trigger_threshold);
}

static void refresh_view_locked(const PadConfig *cfg, const char *status) {
    int action;
    g_view.visible = g_list_open;
    g_view.list_open = g_list_open;
    g_view.focused = g_focused;
    g_view.listening = g_listening_action >= 0;
    g_view.selected = g_selected;
    g_view.scroll = g_scroll;
    g_view.tab = g_tab;
    g_view.held = g_capture.held;
    g_view.remain_ms = pad_capture_remaining_ms(&g_capture, GetTickCount());
    if (status) {
        lstrcpynA(g_view.status, status, (int)sizeof(g_view.status));
    }
    if (cfg) {
        for (action = 0; action < PAD_ACT_COUNT; action++) {
            pad_bind_format(&cfg->bind[action], g_view.binds[action], (int)sizeof(g_view.binds[action]));
        }
    }
    InterlockedExchange(&g_capture_input, g_list_open ? 1 : 0);
}

static int tab_rows(void) {
    if (pad_tab_is_options(g_tab)) {
        return pad_option_count();
    }
    return pad_tab_action_count(g_tab);
}

static int selected_row(void) {
    if (pad_tab_is_options(g_tab)) {
        return g_selected;
    }
    return pad_tab_row(g_selected);
}

static void ensure_selection_visible(void) {
    int row = selected_row();
    if (row < 0) {
        row = 0;
    }
    if (row < g_scroll) {
        g_scroll = row;
    }
    if (row >= g_scroll + MENU_ROWS) {
        g_scroll = row - MENU_ROWS + 1;
    }
}

static void select_tab(int tab) {
    int count;
    if (tab < 0) {
        tab = pad_tab_count() - 1;
    }
    if (tab >= pad_tab_count()) {
        tab = 0;
    }
    g_tab = tab;
    count = tab_rows();
    if (pad_tab_is_options(g_tab)) {
        g_selected = 0;
    } else {
        g_selected = count > 0 ? pad_tab_action(g_tab, 0) : 0;
    }
    g_scroll = 0;
}

static void finish_listen(const char *status) {
    g_listening_action = -1;
    memset(&g_capture, 0, sizeof(g_capture));
    lstrcpynA(g_view.status, status, (int)sizeof(g_view.status));
}

static void open_action_list(const PadConfig *cfg) {
    g_list_open = 1;
    g_focused = 1;
    g_tab = 0;
    g_selected = pad_tab_action(0, 0);
    g_scroll = 0;
    g_have_prev = 0;
    g_listening_action = -1;
    refresh_view_locked(cfg, MENU_HELP);
}

static void close_action_list(const PadConfig *cfg) {
    g_list_open = 0;
    g_focused = 0;
    g_listening_action = -1;
    memset(&g_capture, 0, sizeof(g_capture));
    refresh_view_locked(cfg, "");
    log_line("controller actions menu closed");
}

static void handle_menu(const PadConfig *cfg, const PadState *pad, int have_pad) {
    DWORD now = GetTickCount();
    int confirm_now;
    int cancel_now;
    int confirm_was;
    int cancel_was;
    int up_now;
    int down_now;
    int clear_now;
    int clear_was;
    int keep_now;
    int keep_was;
    int tab_left_now;
    int tab_left_was;
    int tab_right_now;
    int tab_right_was;
    int rows;
    int row;
    char status[160];
    int escape_now = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    int escape_pressed = escape_now && !g_escape_was;
    g_escape_was = escape_now;

    if (escape_pressed) {
        if (g_listening_action >= 0) {
            finish_listen("Binding cancelled.");
        } else {
            close_action_list(cfg);
            return;
        }
    }

    if (!have_pad) {
        g_have_prev = 0;
        refresh_view_locked(cfg, "No controller detected. Connect the pad the game is using.");
        return;
    }
    if (!g_have_prev) {
        g_prev = *pad;
        g_have_prev = 1;
    }

    if (g_listening_action >= 0) {
        PadCaptureStatus result = pad_capture_update(&g_capture, pad, now);
        if (result == PAD_CAPTURE_WAIT_RELEASE) {
            refresh_view_locked(cfg, "Release the controller, then press the new binding.");
        } else if (result == PAD_CAPTURE_LISTEN) {
            char chord[48];
            PadChord held;
            held.buttons = g_capture.chord;
            if (g_capture.saw_input) {
                pad_chord_format(held, chord, (int)sizeof(chord));
                snprintf(status, sizeof(status), "Listening %u.%u s    %s",
                         (unsigned)(g_view.remain_ms / 1000), (unsigned)((g_view.remain_ms / 100) % 10), chord);
            } else {
                snprintf(status, sizeof(status), "Listening %u.%u s    hold buttons together for a chord",
                         (unsigned)(pad_capture_remaining_ms(&g_capture, now) / 1000),
                         (unsigned)((pad_capture_remaining_ms(&g_capture, now) / 100) % 10));
            }
            refresh_view_locked(cfg, status);
        } else if (result == PAD_CAPTURE_DONE) {
            PadChord chord;
            char text[48];
            chord.buttons = g_capture.chord;
            pad_chord_format(chord, text, (int)sizeof(text));
            if (pad_runtime_bind_action(g_listening_action, chord)) {
                snprintf(status, sizeof(status), "%s is now %s.", pad_action_label(g_listening_action), text);
            } else {
                snprintf(status, sizeof(status), "Could not save %s.", pad_action_label(g_listening_action));
            }
            finish_listen(status);
            refresh_view_locked(pad_runtime_config(), status);
        } else if (result == PAD_CAPTURE_TIMEOUT) {
            finish_listen("No controller input. Binding unchanged.");
            refresh_view_locked(cfg, "No controller input. Binding unchanged.");
        }
        g_prev = *pad;
        return;
    }

    confirm_now = bind_is_down(cfg, ACT_CONFIRM, BTN_A, pad);
    cancel_now = bind_is_down(cfg, ACT_CANCEL, BTN_B, pad);
    confirm_was = bind_is_down(cfg, ACT_CONFIRM, BTN_A, &g_prev);
    cancel_was = bind_is_down(cfg, ACT_CANCEL, BTN_B, &g_prev);
    up_now = (pad->buttons & XINPUT_GAMEPAD_DPAD_UP) || pad->ly > 16000;
    down_now = (pad->buttons & XINPUT_GAMEPAD_DPAD_DOWN) || pad->ly < -16000;
    clear_now = (pad->buttons & XINPUT_GAMEPAD_X) != 0;
    clear_was = (g_prev.buttons & XINPUT_GAMEPAD_X) != 0;
    keep_now = (pad->buttons & XINPUT_GAMEPAD_Y) != 0;
    keep_was = (g_prev.buttons & XINPUT_GAMEPAD_Y) != 0;
    tab_left_now = (pad->buttons & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_DPAD_LEFT)) != 0;
    tab_left_was = (g_prev.buttons & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_DPAD_LEFT)) != 0;
    tab_right_now = (pad->buttons & (XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_DPAD_RIGHT)) != 0;
    tab_right_was = (g_prev.buttons & (XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_DPAD_RIGHT)) != 0;
    rows = tab_rows();
    row = selected_row();
    if (row < 0) {
        row = 0;
        g_selected = pad_tab_is_options(g_tab) ? 0 : pad_tab_action(g_tab, 0);
    }

    if (cancel_now && !cancel_was) {
        close_action_list(cfg);
        g_prev = *pad;
        return;
    }
    if (pad_tab_is_options(g_tab)) {
        if (clear_now && !clear_was && !keep_now) {
            int job = pad_option_job(g_selected);
            if (job > 0 && pad_runtime_delete_job_profile(job)) {
                snprintf(status, sizeof(status), "%s profile removed.", pad_vocation_name(job));
            } else if (job > 0) {
                snprintf(status, sizeof(status), "%s is using the shared bindings.", pad_vocation_name(job));
            } else {
                snprintf(status, sizeof(status), "X removes a vocation profile.");
            }
            refresh_view_locked(pad_runtime_config(), status);
            g_prev = *pad;
            return;
        }
    } else if ((clear_now && !clear_was && !keep_now) || (keep_now && !keep_was && !clear_now)) {
        PadChord chord;
        const char *name = clear_now ? "None" : "Default";
        if (!pad_action_available(g_selected)) {
            refresh_view_locked(cfg, "Your current vocation has no action on this row.");
            g_prev = *pad;
            return;
        }
        chord.buttons = clear_now ? 0 : PAD_CHORD_KEEP;
        if (pad_runtime_bind_action(g_selected, chord)) {
            snprintf(status, sizeof(status), "%s is now %s.", pad_action_label(g_selected), name);
        } else {
            snprintf(status, sizeof(status), "Could not save %s.", pad_action_label(g_selected));
        }
        refresh_view_locked(pad_runtime_config(), status);
        g_prev = *pad;
        return;
    }
    if ((tab_left_now && !tab_left_was) || (tab_right_now && !tab_right_was)) {
        select_tab(tab_right_now && !tab_right_was ? g_tab + 1 : g_tab - 1);
        refresh_view_locked(cfg, pad_tab_is_options(g_tab) ? OPTIONS_HELP : MENU_HELP);
        g_prev = *pad;
        return;
    }
    if ((up_now || down_now) && now - g_repeat_tick >= 160 && rows > 0) {
        if (up_now) {
            row = row > 0 ? row - 1 : rows - 1;
        } else {
            row = row + 1 < rows ? row + 1 : 0;
        }
        g_selected = pad_tab_is_options(g_tab) ? row : pad_tab_action(g_tab, row);
        ensure_selection_visible();
        g_repeat_tick = now;
    }
    if (!up_now && !down_now) {
        g_repeat_tick = 0;
    }
    if (confirm_now && !confirm_was) {
        if (pad_tab_is_options(g_tab)) {
            int job = pad_option_job(g_selected);
            if (g_selected == 0) {
                int current = pad_runtime_job();
                snprintf(status, sizeof(status), "Current vocation: %s.",
                         current ? pad_vocation_name(current) : "not detected yet");
            } else if (g_selected == 1) {
                int enabled = !pad_runtime_profiles_enabled();
                if (pad_runtime_set_profiles_enabled(enabled)) {
                    snprintf(status, sizeof(status), "Job profiles are %s.", enabled ? "on" : "off");
                } else {
                    snprintf(status, sizeof(status), "Could not save the job profile setting.");
                }
            } else if (job > 0 && pad_runtime_create_job_profile(job)) {
                snprintf(status, sizeof(status), "%s profile created.", pad_vocation_name(job));
            } else {
                snprintf(status, sizeof(status), "Could not save that vocation profile.");
            }
            refresh_view_locked(pad_runtime_config(), status);
            g_prev = *pad;
            return;
        }
        if (!pad_action_available(g_selected)) {
            refresh_view_locked(cfg, "Your current vocation has no action on this row.");
            g_prev = *pad;
            return;
        }
        g_listening_action = g_selected;
        pad_capture_start(&g_capture, cfg->trigger_threshold);
        refresh_view_locked(cfg, "Release the controller, then press the new binding.");
        g_prev = *pad;
        return;
    }

    if (g_view.status[0] == 0 || strcmp(g_view.status, MENU_HELP) == 0 || strcmp(g_view.status, OPTIONS_HELP) == 0) {
        refresh_view_locked(cfg, pad_tab_is_options(g_tab) ? OPTIONS_HELP : MENU_HELP);
    } else {
        refresh_view_locked(cfg, g_view.status);
    }
    g_prev = *pad;
}

static void fill_rect(unsigned char *pixels, int stride, int x, int y, int w, int h, unsigned char b, unsigned char g,
                      unsigned char r, unsigned char a) {
    int yy;
    for (yy = 0; yy < h; yy++) {
        int xx;
        unsigned char *row = pixels + (y + yy) * stride + x * 4;
        for (xx = 0; xx < w; xx++) {
            row[xx * 4 + 0] = b;
            row[xx * 4 + 1] = g;
            row[xx * 4 + 2] = r;
            row[xx * 4 + 3] = a;
        }
    }
}

static int hovered_action(const MenuView *view, float panel_left, float panel_top) {
    POINT cursor;
    int row;
    int mouse_x;
    int mouse_y;
    if (!view) {
        return -1;
    }
    if (g_game_window && GetCursorPos(&cursor) && ScreenToClient(g_game_window, &cursor)) {
        mouse_x = cursor.x - (int)panel_left;
        mouse_y = cursor.y - (int)panel_top;
        if (mouse_x >= 0 && mouse_x < PANEL_W && mouse_y >= 0 && mouse_y < PANEL_H) {
            for (row = 0; row < MENU_ROWS; row++) {
                int action = pad_tab_is_options(view->tab) ? view->scroll + row
                                                           : pad_tab_action(view->tab, view->scroll + row);
                int top = ROW_TOP + row * ROW_STEP;
                if (pad_tab_is_options(view->tab)) {
                    if (action >= pad_option_count()) {
                        break;
                    }
                } else if (action < 0) {
                    break;
                }
                if (mouse_x >= 12 && mouse_x < PANEL_W - 12 && mouse_y >= top && mouse_y < top + 28) {
                    return action;
                }
            }
            return -1;
        }
    }
    return view->selected;
}

static void release_menu_textures(void) {
    if (g_texture) {
        IDirect3DTexture9_Release(g_texture);
        g_texture = NULL;
    }
    if (g_tooltip_texture) {
        IDirect3DTexture9_Release(g_tooltip_texture);
        g_tooltip_texture = NULL;
    }
    g_texture_device = NULL;
}

static void draw_quad(IDirect3DDevice9 *device, IDirect3DTexture9 *texture, float left, float top, float width,
                      float height) {
    struct Vertex {
        float x, y, z, rhw;
        DWORD color;
        float u, v;
    } quad[4];
    quad[0] = (struct Vertex){left, top, 0, 1, 0xFFFFFFFF, 0, 0};
    quad[1] = (struct Vertex){left + width, top, 0, 1, 0xFFFFFFFF, 1, 0};
    quad[2] = (struct Vertex){left, top + height, 0, 1, 0xFFFFFFFF, 0, 1};
    quad[3] = (struct Vertex){left + width, top + height, 0, 1, 0xFFFFFFFF, 1, 1};
    IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)texture);
    IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
}

static void draw_tooltip(IDirect3DDevice9 *device, int action, int options, float panel_left, float panel_top, int row,
                         const D3DVIEWPORT9 *viewport) {
    HDC screen;
    HDC memory;
    HBITMAP bitmap;
    HBITMAP old_bitmap;
    HFONT font;
    HFONT old_font;
    BITMAPINFO info;
    void *bits = NULL;
    D3DLOCKED_RECT locked;
    RECT rect;
    float tip_left;
    float tip_top;
    const char *hint;
    const char *title;
    if (action < 0 || !viewport) {
        return;
    }
    if (options) {
        title = pad_option_label(action);
        hint = pad_option_hint(action);
    } else {
        title = pad_action_label(action);
        hint = pad_action_hint(action);
    }
    if (!hint[0]) {
        return;
    }
    if (!g_tooltip_texture || g_texture_device != device) {
        if (g_tooltip_texture) {
            IDirect3DTexture9_Release(g_tooltip_texture);
            g_tooltip_texture = NULL;
        }
        if (FAILED(IDirect3DDevice9_CreateTexture(device, TOOLTIP_W, TOOLTIP_H, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                                                  &g_tooltip_texture, NULL))) {
            return;
        }
    }

    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = TOOLTIP_W;
    info.bmiHeader.biHeight = -TOOLTIP_H;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    screen = GetDC(NULL);
    memory = CreateCompatibleDC(screen);
    bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!screen || !memory || !bitmap || !bits) {
        if (bitmap) {
            DeleteObject(bitmap);
        }
        if (memory) {
            DeleteDC(memory);
        }
        if (screen) {
            ReleaseDC(NULL, screen);
        }
        return;
    }
    old_bitmap = (HBITMAP)SelectObject(memory, bitmap);
    memset(bits, 0, (size_t)TOOLTIP_W * TOOLTIP_H * 4);
    font = CreateFontA(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
    old_font = (HFONT)SelectObject(memory, font);
    SetBkMode(memory, TRANSPARENT);
    fill_rect((unsigned char *)bits, TOOLTIP_W * 4, 0, 0, TOOLTIP_W, TOOLTIP_H, 36, 30, 22, 245);
    fill_rect((unsigned char *)bits, TOOLTIP_W * 4, 0, 0, 4, TOOLTIP_H, 62, 52, 32, 255);
    SetTextColor(memory, RGB(236, 214, 164));
    rect.left = 14;
    rect.top = 8;
    rect.right = TOOLTIP_W - 12;
    rect.bottom = 30;
    DrawTextA(memory, title, -1, &rect, DT_LEFT | DT_SINGLELINE);
    SetTextColor(memory, RGB(220, 214, 200));
    rect.top = 32;
    rect.bottom = TOOLTIP_H - 8;
    DrawTextA(memory, hint, -1, &rect, DT_LEFT | DT_WORDBREAK);
    {
        unsigned char *pixels = (unsigned char *)bits;
        int i;
        for (i = 0; i < TOOLTIP_W * TOOLTIP_H; i++) {
            if (pixels[i * 4 + 3] == 0 && (pixels[i * 4] || pixels[i * 4 + 1] || pixels[i * 4 + 2])) {
                pixels[i * 4 + 3] = 255;
            } else if (pixels[i * 4 + 3] == 0) {
                pixels[i * 4 + 0] = 36;
                pixels[i * 4 + 1] = 30;
                pixels[i * 4 + 2] = 22;
                pixels[i * 4 + 3] = 235;
            }
        }
    }
    if (SUCCEEDED(IDirect3DTexture9_LockRect(g_tooltip_texture, 0, &locked, NULL, 0))) {
        int y;
        for (y = 0; y < TOOLTIP_H; y++) {
            memcpy((unsigned char *)locked.pBits + y * locked.Pitch, (unsigned char *)bits + y * TOOLTIP_W * 4,
                   (size_t)TOOLTIP_W * 4);
        }
        IDirect3DTexture9_UnlockRect(g_tooltip_texture, 0);
    }
    SelectObject(memory, old_font);
    SelectObject(memory, old_bitmap);
    DeleteObject(font);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(NULL, screen);

    tip_left = panel_left - TOOLTIP_W - 10.0f;
    tip_top = panel_top + (float)(ROW_TOP + row * ROW_STEP) - 8.0f;
    if (tip_left < 8.0f) {
        tip_left = panel_left + 16.0f;
        tip_top = panel_top + (float)PANEL_H - (float)TOOLTIP_H - 64.0f;
    }
    if (tip_top < 8.0f) {
        tip_top = 8.0f;
    }
    if (tip_top + TOOLTIP_H > (float)viewport->Height - 8.0f) {
        tip_top = (float)viewport->Height - (float)TOOLTIP_H - 8.0f;
    }
    draw_quad(device, g_tooltip_texture, tip_left, tip_top, (float)TOOLTIP_W, (float)TOOLTIP_H);
}

static void draw_panel(IDirect3DDevice9 *device) {
    MenuView view;
    HDC screen;
    HDC memory;
    HBITMAP bitmap;
    HBITMAP old_bitmap;
    HFONT font;
    HFONT old_font;
    BITMAPINFO info;
    void *bits = NULL;
    D3DLOCKED_RECT locked;
    int row;
    RECT rect;

    EnterCriticalSection(&g_lock);
    view = g_view;
    LeaveCriticalSection(&g_lock);
    if (!view.visible) {
        return;
    }

    if (!g_texture || g_texture_device != device) {
        release_menu_textures();
        if (FAILED(IDirect3DDevice9_CreateTexture(device, PANEL_W, PANEL_H, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                                                  &g_texture, NULL))) {
            if (!g_logged_texture_fail) {
                log_line("controller actions texture failed");
                g_logged_texture_fail = 1;
            }
            return;
        }
        g_texture_device = device;
    }

    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = PANEL_W;
    info.bmiHeader.biHeight = -PANEL_H;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    screen = GetDC(NULL);
    memory = CreateCompatibleDC(screen);
    bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!screen || !memory || !bitmap || !bits) {
        if (bitmap) {
            DeleteObject(bitmap);
        }
        if (memory) {
            DeleteDC(memory);
        }
        if (screen) {
            ReleaseDC(NULL, screen);
        }
        return;
    }
    old_bitmap = (HBITMAP)SelectObject(memory, bitmap);
    memset(bits, 0, (size_t)PANEL_W * PANEL_H * 4);
    font = CreateFontA(24, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
    old_font = (HFONT)SelectObject(memory, font);
    SetBkMode(memory, TRANSPARENT);
    {
        fill_rect((unsigned char *)bits, PANEL_W * 4, 0, 0, PANEL_W, PANEL_H, 18, 16, 14, 230);
        fill_rect((unsigned char *)bits, PANEL_W * 4, 0, 0, PANEL_W, 108, 28, 24, 20, 245);
        SetTextColor(memory, RGB(236, 214, 164));
        rect.left = 18;
        rect.top = 8;
        rect.right = PANEL_W - 18;
        rect.bottom = 32;
        DrawTextA(memory, "Controller Actions", -1, &rect, DT_LEFT | DT_SINGLELINE);
        rect.top = 32;
        rect.bottom = 54;
        {
            char subtitle[96];
            int job = pad_vocation();
            if (job > 0) {
                snprintf(subtitle, sizeof(subtitle), "Back + Right Stick, or Insert    %s", pad_vocation_name(job));
            } else {
                snprintf(subtitle, sizeof(subtitle), "Back + Right Stick, or Insert");
            }
            DrawTextA(memory, subtitle, -1, &rect, DT_LEFT | DT_SINGLELINE);
        }
        {
            int tab;
            int tab_x = 18;
            for (tab = 0; tab < pad_tab_count(); tab++) {
                const char *label = pad_tab_label(tab);
                int width = (int)strlen(label) * 11 + 22;
                if (tab == view.tab) {
                    fill_rect((unsigned char *)bits, PANEL_W * 4, tab_x, 62, width, 32, 62, 52, 32, 255);
                }
                SetTextColor(memory, tab == view.tab ? RGB(255, 236, 190) : RGB(196, 186, 160));
                TextOutA(memory, tab_x + 10, 68, label, (int)strlen(label));
                tab_x += width + 8;
            }
        }

        for (row = 0; row < MENU_ROWS; row++) {
            char line[96];
            char value[48];
            int selected;
            int available = 1;
            if (pad_tab_is_options(view.tab)) {
                int option = view.scroll + row;
                int job;
                if (option >= pad_option_count()) {
                    break;
                }
                selected = option == view.selected;
                if (option == 0) {
                    job = pad_vocation();
                    snprintf(value, sizeof(value), "%s", job > 0 ? pad_vocation_name(job) : "Not detected");
                } else if (option == 1) {
                    snprintf(value, sizeof(value), "%s", pad_runtime_profiles_enabled() ? "On" : "Off");
                } else {
                    job = pad_option_job(option);
                    snprintf(value, sizeof(value), "%s", pad_runtime_job_profile_exists(job) ? "Created" : "Shared");
                }
                snprintf(line, sizeof(line), "%s", pad_option_label(option));
            } else {
                int action = pad_tab_action(view.tab, view.scroll + row);
                if (action < 0) {
                    break;
                }
                selected = action == view.selected;
                available = pad_action_available(action);
                snprintf(line, sizeof(line), "%s", pad_action_label(action));
                snprintf(value, sizeof(value), "%s", view.binds[action]);
            }
            if (selected) {
                fill_rect((unsigned char *)bits, PANEL_W * 4, 12, ROW_TOP + row * ROW_STEP, PANEL_W - 24, 28, 48, 42, 28,
                          255);
            }
            if (!available) {
                SetTextColor(memory, RGB(128, 124, 116));
            } else {
                SetTextColor(memory, selected ? RGB(255, 236, 190) : RGB(220, 214, 200));
            }
            TextOutA(memory, 24, 118 + row * 32, line, (int)strlen(line));
            TextOutA(memory, 460, 118 + row * 32, value, (int)strlen(value));
        }

        SetTextColor(memory, RGB(196, 186, 160));
        rect.left = 18;
        rect.top = PANEL_H - 52;
        rect.right = PANEL_W - 18;
        rect.bottom = PANEL_H - 12;
        DrawTextA(memory, view.status, -1, &rect, DT_LEFT | DT_WORDBREAK);
    }

    /* GDI leaves alpha at 0. Make drawn pixels opaque enough to read over the game. */
    {
        unsigned char *pixels = (unsigned char *)bits;
        int i;
        for (i = 0; i < PANEL_W * PANEL_H; i++) {
            if (pixels[i * 4 + 3] == 0 && (pixels[i * 4] || pixels[i * 4 + 1] || pixels[i * 4 + 2])) {
                pixels[i * 4 + 3] = 255;
            } else if (pixels[i * 4 + 3] == 0) {
                pixels[i * 4 + 0] = 18;
                pixels[i * 4 + 1] = 16;
                pixels[i * 4 + 2] = 14;
                pixels[i * 4 + 3] = 220;
            }
        }
    }

    if (SUCCEEDED(IDirect3DTexture9_LockRect(g_texture, 0, &locked, NULL, 0))) {
        int y;
        for (y = 0; y < PANEL_H; y++) {
            memcpy((unsigned char *)locked.pBits + y * locked.Pitch, (unsigned char *)bits + y * PANEL_W * 4,
                   (size_t)PANEL_W * 4);
        }
        IDirect3DTexture9_UnlockRect(g_texture, 0);
    }

    SelectObject(memory, old_font);
    SelectObject(memory, old_bitmap);
    DeleteObject(font);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(NULL, screen);

    {
        D3DVIEWPORT9 viewport;
        float left;
        float top;
        int hover;
        int hover_row;
        IDirect3DDevice9_GetViewport(device, &viewport);
        left = (float)viewport.Width - PANEL_W - 36.0f;
        top = 48.0f;
        if (left < 16.0f) {
            left = 16.0f;
        }
        hover = hovered_action(&view, left, top);
        hover_row = hover >= 0 ? (pad_tab_is_options(view.tab) ? hover : pad_tab_row(hover)) - view.scroll : 0;
        if (hover_row < 0) {
            hover_row = 0;
        }
        {
            IDirect3DStateBlock9 *state = NULL;
            IDirect3DVertexShader9 *vertex_shader = NULL;
            IDirect3DPixelShader9 *pixel_shader = NULL;
            DWORD fvf = 0;
            IDirect3DBaseTexture9 *texture = NULL;
            DWORD alpha = 0, src_blend = 0, dst_blend = 0, zenable = 0, cull = 0, lighting = 0;
            DWORD zwrite = 0, alpha_test = 0, fog = 0, scissor = 0;
            if (SUCCEEDED(IDirect3DDevice9_CreateStateBlock(device, D3DSBT_ALL, &state)) && state) {
                IDirect3DStateBlock9_Capture(state);
            } else {
                state = NULL;
                IDirect3DDevice9_GetVertexShader(device, &vertex_shader);
                IDirect3DDevice9_GetPixelShader(device, &pixel_shader);
                IDirect3DDevice9_GetFVF(device, &fvf);
                IDirect3DDevice9_GetTexture(device, 0, &texture);
                IDirect3DDevice9_GetRenderState(device, D3DRS_ALPHABLENDENABLE, &alpha);
                IDirect3DDevice9_GetRenderState(device, D3DRS_SRCBLEND, &src_blend);
                IDirect3DDevice9_GetRenderState(device, D3DRS_DESTBLEND, &dst_blend);
                IDirect3DDevice9_GetRenderState(device, D3DRS_ZENABLE, &zenable);
                IDirect3DDevice9_GetRenderState(device, D3DRS_CULLMODE, &cull);
                IDirect3DDevice9_GetRenderState(device, D3DRS_LIGHTING, &lighting);
                IDirect3DDevice9_GetRenderState(device, D3DRS_ZWRITEENABLE, &zwrite);
                IDirect3DDevice9_GetRenderState(device, D3DRS_ALPHATESTENABLE, &alpha_test);
                IDirect3DDevice9_GetRenderState(device, D3DRS_FOGENABLE, &fog);
                IDirect3DDevice9_GetRenderState(device, D3DRS_SCISSORTESTENABLE, &scissor);
            }
            IDirect3DDevice9_SetVertexShader(device, NULL);
            IDirect3DDevice9_SetPixelShader(device, NULL);
            IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
            IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHABLENDENABLE, TRUE);
            IDirect3DDevice9_SetRenderState(device, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
            IDirect3DDevice9_SetRenderState(device, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
            IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, FALSE);
            IDirect3DDevice9_SetRenderState(device, D3DRS_ZWRITEENABLE, FALSE);
            IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHATESTENABLE, FALSE);
            IDirect3DDevice9_SetRenderState(device, D3DRS_FOGENABLE, FALSE);
            IDirect3DDevice9_SetRenderState(device, D3DRS_SCISSORTESTENABLE, FALSE);
            IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);
            IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
            draw_quad(device, g_texture, left, top, (float)PANEL_W, (float)PANEL_H);
            draw_tooltip(device, hover, pad_tab_is_options(view.tab), left, top, hover_row, &viewport);
            if (state) {
                IDirect3DStateBlock9_Apply(state);
                IDirect3DStateBlock9_Release(state);
            } else {
                IDirect3DDevice9_SetVertexShader(device, vertex_shader);
                IDirect3DDevice9_SetPixelShader(device, pixel_shader);
                IDirect3DDevice9_SetFVF(device, fvf);
                IDirect3DDevice9_SetTexture(device, 0, texture);
                IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHABLENDENABLE, alpha);
                IDirect3DDevice9_SetRenderState(device, D3DRS_SRCBLEND, src_blend);
                IDirect3DDevice9_SetRenderState(device, D3DRS_DESTBLEND, dst_blend);
                IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, zenable);
                IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, cull);
                IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, lighting);
                IDirect3DDevice9_SetRenderState(device, D3DRS_ZWRITEENABLE, zwrite);
                IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHATESTENABLE, alpha_test);
                IDirect3DDevice9_SetRenderState(device, D3DRS_FOGENABLE, fog);
                IDirect3DDevice9_SetRenderState(device, D3DRS_SCISSORTESTENABLE, scissor);
                if (vertex_shader) {
                    IDirect3DVertexShader9_Release(vertex_shader);
                }
                if (pixel_shader) {
                    IDirect3DPixelShader9_Release(pixel_shader);
                }
                if (texture) {
                    IDirect3DBaseTexture9_Release(texture);
                }
            }
        }
    }
}

static void draw_if_visible(IDirect3DDevice9 *device) {
    int visible;
    EnterCriticalSection(&g_lock);
    visible = g_view.visible;
    LeaveCriticalSection(&g_lock);
    if (!device || !visible || g_drew_frame) {
        return;
    }
    {
        D3DDEVICE_CREATION_PARAMETERS created;
        if (SUCCEEDED(IDirect3DDevice9_GetCreationParameters(device, &created))) {
            g_game_window = created.hFocusWindow;
        }
    }
    draw_panel(device);
    g_drew_frame = 1;
    if (!g_logged_draw) {
        log_line("controller actions menu drawn");
        g_logged_draw = 1;
    }
}

static HRESULT WINAPI hook_end_scene(IDirect3DDevice9 *device) {
    draw_if_visible(device);
    if (!g_end_scene) {
        return D3DERR_INVALIDCALL;
    }
    return g_end_scene(device);
}

static HRESULT WINAPI hook_present(IDirect3DDevice9 *device, const RECT *src, const RECT *dst, HWND window,
                                   const RGNDATA *dirty) {
    HRESULT result;
    if (!g_drew_frame && device) {
        IDirect3DDevice9_BeginScene(device);
        draw_if_visible(device);
        IDirect3DDevice9_EndScene(device);
    }
    if (!g_present) {
        return D3DERR_INVALIDCALL;
    }
    result = g_present(device, src, dst, window, dirty);
    g_drew_frame = 0;
    return result;
}

static HRESULT WINAPI hook_reset(IDirect3DDevice9 *device, D3DPRESENT_PARAMETERS *params) {
    release_menu_textures();
    return g_reset(device, params);
}

static int patch_vtable(void **vtable, int slot, void *replacement, void **original) {
    DWORD old_protect;
    if (!vtable || !replacement) {
        return 0;
    }
    if (original && !*original) {
        *original = vtable[slot];
    }
    if (!VirtualProtect(&vtable[slot], sizeof(void *), PAGE_EXECUTE_READWRITE, &old_protect)) {
        return 0;
    }
    vtable[slot] = replacement;
    VirtualProtect(&vtable[slot], sizeof(void *), old_protect, &old_protect);
    return 1;
}

static void hook_game_device(IDirect3DDevice9 *device) {
    void **vtable;
    if (!device) {
        return;
    }
    vtable = *(void ***)device;
    patch_vtable(vtable, 42, (void *)hook_end_scene, (void **)&g_end_scene);
    patch_vtable(vtable, 17, (void *)hook_present, (void **)&g_present);
    patch_vtable(vtable, 16, (void *)hook_reset, (void **)&g_reset);
    if (g_end_scene && g_reset && !g_draw_ready) {
        g_draw_ready = 1;
        log_line("controller actions menu ready");
    }
}

static HRESULT WINAPI hook_d3d_create_device(IDirect3D9 *d3d, UINT adapter, D3DDEVTYPE type, HWND window, DWORD flags,
                                             D3DPRESENT_PARAMETERS *params, IDirect3DDevice9 **device) {
    HRESULT result;
    if (!g_d3d_create_device) {
        return D3DERR_INVALIDCALL;
    }
    result = g_d3d_create_device(d3d, adapter, type, window, flags, params, device);
    if (SUCCEEDED(result) && device && *device) {
        hook_game_device(*device);
    }
    return result;
}

static int install_d3d_hook(void) {
    WNDCLASSA wc;
    HWND window;
    IDirect3D9 *d3d;
    IDirect3DDevice9 *device = NULL;
    D3DPRESENT_PARAMETERS pp;
    void **d3d_vtable;
    HMODULE module;

    if (g_draw_ready) {
        return 1;
    }
    module = GetModuleHandleA("d3d9.dll");
    if (!module) {
        module = LoadLibraryA("d3d9.dll");
    }
    if (!module) {
        return 0;
    }
    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d3d) {
        return 0;
    }
    d3d_vtable = *(void ***)d3d;
    patch_vtable(d3d_vtable, 16, (void *)hook_d3d_create_device, (void **)&g_d3d_create_device);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "DDOPadBindD3D";
    RegisterClassA(&wc);
    window = CreateWindowA(wc.lpszClassName, "", WS_OVERLAPPED, 0, 0, 32, 32, NULL, NULL, wc.hInstance, NULL);
    if (!window) {
        IDirect3D9_Release(d3d);
        return 0;
    }
    memset(&pp, 0, sizeof(pp));
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow = window;
    if (!g_d3d_create_device ||
        FAILED(g_d3d_create_device(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING,
                                   &pp, &device)) ||
        !device) {
        if (!g_logged_d3d_fail) {
            log_line("controller actions dummy device failed");
            g_logged_d3d_fail = 1;
        }
        IDirect3D9_Release(d3d);
        DestroyWindow(window);
        return 0;
    }
    hook_game_device(device);
    IDirect3DDevice9_Release(device);
    IDirect3D9_Release(d3d);
    DestroyWindow(window);
    return g_draw_ready;
}

static int device_is_pad(IDirectInputDevice8 *device) {
    DIDEVCAPS caps;
    DWORD type;
    memset(&caps, 0, sizeof(caps));
    caps.dwSize = sizeof(caps);
    if (FAILED(IDirectInputDevice8_GetCapabilities(device, &caps))) {
        return 0;
    }
    type = GET_DIDEVICE_TYPE(caps.dwDevType);
    return type == DI8DEVTYPE_GAMEPAD || type == DI8DEVTYPE_JOYSTICK || type == DI8DEVTYPE_DRIVING ||
           type == DI8DEVTYPE_FLIGHT || type == DI8DEVTYPE_1STPERSON;
}

static HRESULT WINAPI hook_device_state(IDirectInputDevice8 *device, DWORD size, LPVOID data) {
    HRESULT result = g_get_device_state(device, size, data);
    if (SUCCEEDED(result) && data && ingamemenu_captures_input() && device_is_pad(device)) {
        memset(data, 0, size);
        if (size >= sizeof(DIJOYSTATE)) {
            DIJOYSTATE *joy = (DIJOYSTATE *)data;
            int i;
            for (i = 0; i < 4; i++) {
                joy->rgdwPOV[i] = 0xFFFFFFFFu;
            }
        }
    }
    return result;
}

static HRESULT WINAPI hook_device_data(IDirectInputDevice8 *device, DWORD size, LPDIDEVICEOBJECTDATA data, LPDWORD count,
                                       DWORD flags) {
    HRESULT result = g_get_device_data(device, size, data, count, flags);
    if (SUCCEEDED(result) && count && ingamemenu_captures_input() && device_is_pad(device)) {
        *count = 0;
    }
    return result;
}

static HRESULT WINAPI hook_create_device(IDirectInput8 *dinput, REFGUID guid, IDirectInputDevice8 **device,
                                         LPUNKNOWN outer) {
    HRESULT result = g_create_device(dinput, guid, device, outer);
    if (SUCCEEDED(result) && device && *device) {
        void **vtable = *(void ***)*device;
        patch_vtable(vtable, 9, (void *)hook_device_state, (void **)&g_get_device_state);
        patch_vtable(vtable, 10, (void *)hook_device_data, (void **)&g_get_device_data);
    }
    return result;
}

static HRESULT WINAPI hook_dinput_create(HINSTANCE instance, DWORD version, REFIID riid, LPVOID *out, LPUNKNOWN outer) {
    HRESULT result;
    if (!g_dinput_create) {
        return DIERR_NOTINITIALIZED;
    }
    result = g_dinput_create(instance, version, riid, out, outer);
    if (SUCCEEDED(result) && out && *out) {
        void **vtable = *(void ***)*out;
        patch_vtable(vtable, 3, (void *)hook_create_device, (void **)&g_create_device);
    }
    return result;
}

static int patch_iat(const char *dll_name, const char *func_name, void *replacement, void **original) {
    unsigned char *base = (unsigned char *)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt;
    IMAGE_IMPORT_DESCRIPTOR *imports;
    DWORD import_rva;
    if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return 0;
    }
    nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    import_rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!import_rva) {
        return 0;
    }
    imports = (IMAGE_IMPORT_DESCRIPTOR *)(base + import_rva);
    for (; imports->Name; imports++) {
        const char *name = (const char *)(base + imports->Name);
        IMAGE_THUNK_DATA *thunk;
        IMAGE_THUNK_DATA *lookup;
        if (lstrcmpiA(name, dll_name) != 0) {
            continue;
        }
        thunk = (IMAGE_THUNK_DATA *)(base + imports->FirstThunk);
        lookup = imports->OriginalFirstThunk ? (IMAGE_THUNK_DATA *)(base + imports->OriginalFirstThunk) : thunk;
        for (; lookup->u1.AddressOfData; lookup++, thunk++) {
            DWORD old_protect;
            IMAGE_IMPORT_BY_NAME *import_name;
            if (IMAGE_SNAP_BY_ORDINAL(lookup->u1.Ordinal)) {
                continue;
            }
            import_name = (IMAGE_IMPORT_BY_NAME *)(base + lookup->u1.AddressOfData);
            if (lstrcmpA((char *)import_name->Name, func_name) != 0) {
                continue;
            }
            if (original && !*original) {
                *original = (void *)thunk->u1.Function;
            }
            if (!VirtualProtect(&thunk->u1.Function, sizeof(void *), PAGE_READWRITE, &old_protect)) {
                return 0;
            }
            thunk->u1.Function = (ULONG_PTR)replacement;
            VirtualProtect(&thunk->u1.Function, sizeof(void *), old_protect, &old_protect);
            return 1;
        }
    }
    return 0;
}

static DWORD WINAPI menu_thread(LPVOID param) {
    (void)param;
    log_line("controller actions menu started");
    for (;;) {
        const PadConfig *cfg = pad_runtime_config();
        PadState pad;
        int have_pad;
        if (!g_draw_ready) {
            install_d3d_hook();
        }
        if (!g_dinput_create) {
            HMODULE dinput = GetModuleHandleA("dinput8.dll");
            if (dinput && !g_dinput_create) {
                g_dinput_create = (DirectInput8CreateFn)GetProcAddress(dinput, "DirectInput8Create");
            }
            patch_iat("dinput8.dll", "DirectInput8Create", (void *)hook_dinput_create, (void **)&g_dinput_create);
            patch_iat("DINPUT8.dll", "DirectInput8Create", (void *)hook_dinput_create, (void **)&g_dinput_create);
        }
        have_pad = read_pad(&pad);
        {
            int insert_now = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
            int chord_now = have_pad && chord_opens_menu(&pad);
            int open_now = (insert_now && !g_insert_was) || (chord_now && !g_chord_was);
            g_insert_was = insert_now;
            g_chord_was = chord_now;
            EnterCriticalSection(&g_lock);
            if (cfg && open_now && !g_list_open) {
                open_action_list(cfg);
                log_line("controller actions menu opened");
            }
            if (g_list_open && cfg) {
                g_view.pad_connected = have_pad;
                handle_menu(cfg, &pad, have_pad);
            }
            LeaveCriticalSection(&g_lock);
        }
        Sleep(16);
    }
    return 0;
}

void ingamemenu_start(const char *log_path) {
    if (g_started) {
        return;
    }
    if (!g_lock_ready) {
        InitializeCriticalSection(&g_lock);
        g_lock_ready = 1;
    }
    if (log_path) {
        lstrcpynA(g_log_path, log_path, MAX_PATH);
    }
    g_started = 1;
    CreateThread(NULL, 0, menu_thread, NULL, 0, NULL);
}
