#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define DIRECTINPUT_VERSION 0x0800

#include "ingamemenu.h"

#include "capture.h"
#include "config.h"
#include "runtime.h"

#include <d3d9.h>
#include <dinput.h>
#include <stdio.h>
#include <string.h>

#define MENU_ROWS 12
#define PANEL_W 560
#define PANEL_H 520
#define ENTRY_W 420
#define ENTRY_H 40
#define SCAN_BUDGET_MS 20
#define SCREEN_SCANNING -1
#define SCREEN_NONE 0
#define SCREEN_INPUT 1
#define SCREEN_BLOCKED 2

typedef HRESULT(WINAPI *EndSceneFn)(IDirect3DDevice9 *);
typedef HRESULT(WINAPI *ResetFn)(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *);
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
static int g_input_screen;
static int g_list_open;
static int g_focused;
static int g_listening_action = -1;
static PadCapture g_capture;
static PadState g_prev;
static int g_have_prev;
static DWORD g_repeat_tick;
static int g_logged_screen;
static int g_logged_miss;
static int g_logged_draw;
static int g_logged_blocked;
static float g_entry_left;
static float g_entry_top;
static int g_mouse_was;
static HWND g_game_window;

static EndSceneFn g_end_scene;
static ResetFn g_reset;
static IDirect3DTexture9 *g_texture;
static IDirect3DDevice9 *g_texture_device;
static int g_draw_ready;

static DirectInput8CreateFn g_dinput_create;
static CreateDeviceFn g_create_device;
static GetDeviceStateFn g_get_device_state;
static GetDeviceDataFn g_get_device_data;

static GetStateFn g_get_state;
static HMODULE g_xinput;

static const char *const k_calibration_captions[] = {"Calibration", "キャリブレーション"};
static const wchar_t *const k_calibration_captions_w[] = {L"Calibration", L"キャリブレーション"};
static const char *const k_input_page_captions[] = {"Cursor Speed"};
static const wchar_t *const k_input_page_captions_w[] = {L"Cursor Speed", L"カーソル速度"};
static const char *const k_blocked_captions[] = {"Default Keys", "Check Buttons", "This key can't be changed"};
static const wchar_t *const k_blocked_captions_w[] = {L"Default Keys", L"Check Buttons", L"This key can't be changed"};

static uintptr_t g_scan_addr;
static int g_seen_calibration;
static int g_seen_input_page;
static int g_seen_blocked;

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

int ingamemenu_captures_input(void) {
    return g_capture_input != 0;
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

static int region_readable(DWORD protect) {
    protect &= 0xFF;
    return protect == PAGE_READONLY || protect == PAGE_READWRITE || protect == PAGE_WRITECOPY ||
           protect == PAGE_EXECUTE_READ || protect == PAGE_EXECUTE_READWRITE ||
           protect == PAGE_EXECUTE_WRITECOPY;
}

static int caption_boundary(unsigned char ch) {
    return ch < 0x30 || (ch > 0x39 && ch < 0x41) || (ch > 0x5A && ch < 0x61) || ch > 0x7A;
}

static int match_ascii(const unsigned char *buf, size_t size, size_t at, const char *text) {
    size_t n = strlen(text);
    size_t i;
    if (at + n >= size) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (buf[at + i] != (unsigned char)text[i]) {
            return 0;
        }
    }
    if (buf[at + n] != 0) {
        return 0;
    }
    if (at > 0 && !caption_boundary(buf[at - 1])) {
        return 0;
    }
    return 1;
}

static int match_wide(const unsigned char *buf, size_t size, size_t at, const wchar_t *text) {
    size_t n = 0;
    size_t i;
    while (text[n]) {
        n++;
    }
    if ((at & 1u) != 0 || at + (n + 1) * 2 > size) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        wchar_t ch;
        memcpy(&ch, buf + at + i * 2, 2);
        if (ch != text[i]) {
            return 0;
        }
    }
    {
        wchar_t end = 1;
        memcpy(&end, buf + at + n * 2, 2);
        if (end != 0) {
            return 0;
        }
    }
    if (at >= 2) {
        wchar_t prev = 0;
        memcpy(&prev, buf + at - 2, 2);
        if (prev < 128 && !caption_boundary((unsigned char)prev)) {
            return 0;
        }
    }
    return 1;
}

static void module_range(HMODULE module, uintptr_t *base, uintptr_t *end) {
    *base = (uintptr_t)module;
    *end = *base;
    if (!module) {
        return;
    }
    {
        IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)module;
        if (dos->e_magic == IMAGE_DOS_SIGNATURE) {
            IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((unsigned char *)module + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE) {
                *end = *base + nt->OptionalHeader.SizeOfImage;
            }
        }
    }
}

static int range_overlaps(uintptr_t start, uintptr_t end, uintptr_t other_base, uintptr_t other_end) {
    return other_end > other_base && start < other_end && end > other_base;
}

static int caption_in_list_ascii(const unsigned char *buf, size_t size, size_t at, const char *const *list, int count) {
    int ncap;
    for (ncap = 0; ncap < count; ncap++) {
        if (match_ascii(buf, size, at, list[ncap])) {
            return 1;
        }
    }
    return 0;
}

static int caption_in_list_wide(const unsigned char *buf, size_t size, size_t at, const wchar_t *const *list, int count) {
    int ncap;
    for (ncap = 0; ncap < count; ncap++) {
        if (match_wide(buf, size, at, list[ncap])) {
            return 1;
        }
    }
    return 0;
}

static int caption_start(unsigned char ch) {
    return ch == 'C' || ch == 'D' || ch == 'T' || ch == 'c' || ch == 0xE3;
}

static void note_captions(const unsigned char *buf, size_t want) {
    size_t i;
    for (i = 0; i + 1 < want; i++) {
        if (buf[i] < 0x80 && !caption_start(buf[i])) {
            continue;
        }
        if (!g_seen_calibration &&
            (caption_in_list_ascii(buf, want, i, k_calibration_captions,
                                   (int)(sizeof(k_calibration_captions) / sizeof(k_calibration_captions[0]))) ||
             caption_in_list_wide(buf, want, i, k_calibration_captions_w,
                                  (int)(sizeof(k_calibration_captions_w) / sizeof(k_calibration_captions_w[0]))))) {
            g_seen_calibration = 1;
        }
        if (!g_seen_input_page &&
            (caption_in_list_ascii(buf, want, i, k_input_page_captions,
                                   (int)(sizeof(k_input_page_captions) / sizeof(k_input_page_captions[0]))) ||
             caption_in_list_wide(buf, want, i, k_input_page_captions_w,
                                  (int)(sizeof(k_input_page_captions_w) / sizeof(k_input_page_captions_w[0]))))) {
            g_seen_input_page = 1;
        }
        if (!g_seen_blocked &&
            (caption_in_list_ascii(buf, want, i, k_blocked_captions,
                                   (int)(sizeof(k_blocked_captions) / sizeof(k_blocked_captions[0]))) ||
             caption_in_list_wide(buf, want, i, k_blocked_captions_w,
                                  (int)(sizeof(k_blocked_captions_w) / sizeof(k_blocked_captions_w[0]))))) {
            g_seen_blocked = 1;
        }
        if (g_seen_calibration && g_seen_input_page && g_seen_blocked) {
            return;
        }
    }
}

/* Input page is Calibration plus Cursor Speed. Key Config and the Calibration wizard hide the entry. */
static int scan_input_captions(void) {
    SYSTEM_INFO info;
    uintptr_t limit;
    DWORD started = GetTickCount();
    uintptr_t game_base;
    uintptr_t game_end;
    uintptr_t self_base;
    uintptr_t self_end;
    HMODULE self = NULL;

    module_range(GetModuleHandleA(NULL), &game_base, &game_end);
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)ingamemenu_start, &self);
    module_range(self, &self_base, &self_end);

    GetSystemInfo(&info);
    limit = (uintptr_t)info.lpMaximumApplicationAddress;
    if (g_scan_addr < (uintptr_t)info.lpMinimumApplicationAddress) {
        g_scan_addr = (uintptr_t)info.lpMinimumApplicationAddress;
        g_seen_calibration = 0;
        g_seen_input_page = 0;
        g_seen_blocked = 0;
    }

    while (g_scan_addr < limit && GetTickCount() - started < SCAN_BUDGET_MS) {
        MEMORY_BASIC_INFORMATION mem;
        uintptr_t region_end;
        if (!VirtualQuery((void *)g_scan_addr, &mem, sizeof(mem))) {
            break;
        }
        region_end = (uintptr_t)mem.BaseAddress + mem.RegionSize;
        if (region_end <= g_scan_addr) {
            break;
        }
        if (mem.State == MEM_COMMIT && region_readable(mem.Protect) &&
            !range_overlaps((uintptr_t)mem.BaseAddress, region_end, game_base, game_end) &&
            !range_overlaps((uintptr_t)mem.BaseAddress, region_end, self_base, self_end)) {
            unsigned char buf[4096];
            uintptr_t at = (uintptr_t)mem.BaseAddress;
            if (at < g_scan_addr) {
                at = g_scan_addr;
            }
            while (at < region_end && GetTickCount() - started < SCAN_BUDGET_MS) {
                size_t want = region_end - at;
                if (want > sizeof(buf)) {
                    want = sizeof(buf);
                }
                if (!ReadProcessMemory(GetCurrentProcess(), (void *)at, buf, want, NULL)) {
                    break;
                }
                note_captions(buf, want);
                if (want < sizeof(buf)) {
                    break;
                }
                at += want - 64;
            }
            if (at < region_end && GetTickCount() - started >= SCAN_BUDGET_MS) {
                g_scan_addr = at;
                return SCREEN_SCANNING;
            }
        }
        g_scan_addr = region_end;
    }
    if (g_scan_addr >= limit) {
        int screen = SCREEN_NONE;
        if (g_seen_blocked) {
            screen = SCREEN_BLOCKED;
        } else if (g_seen_calibration && g_seen_input_page) {
            screen = SCREEN_INPUT;
        }
        if (screen == SCREEN_NONE && !g_logged_miss) {
            log_line("system config input captions not found");
            g_logged_miss = 1;
        }
        g_scan_addr = 0;
        g_seen_calibration = 0;
        g_seen_input_page = 0;
        g_seen_blocked = 0;
        return screen;
    }
    return SCREEN_SCANNING;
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
    g_view.visible = g_input_screen;
    g_view.list_open = g_list_open;
    g_view.focused = g_focused;
    g_view.listening = g_listening_action >= 0;
    g_view.selected = g_selected;
    g_view.scroll = g_scroll;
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
    InterlockedExchange(&g_capture_input, (g_view.visible && (g_view.focused || g_view.list_open)) ? 1 : 0);
}

static void ensure_selection_visible(void) {
    if (g_selected < g_scroll) {
        g_scroll = g_selected;
    }
    if (g_selected >= g_scroll + MENU_ROWS) {
        g_scroll = g_selected - MENU_ROWS + 1;
    }
}

static void finish_listen(const char *status) {
    g_listening_action = -1;
    memset(&g_capture, 0, sizeof(g_capture));
    lstrcpynA(g_view.status, status, (int)sizeof(g_view.status));
}

static int mouse_on_entry(void) {
    POINT point;
    RECT client;
    if (!g_game_window || !GetCursorPos(&point) || !ScreenToClient(g_game_window, &point)) {
        return 0;
    }
    if (!GetClientRect(g_game_window, &client)) {
        return 0;
    }
    (void)client;
    return point.x >= (LONG)g_entry_left && point.x <= (LONG)(g_entry_left + ENTRY_W) &&
           point.y >= (LONG)g_entry_top && point.y <= (LONG)(g_entry_top + ENTRY_H);
}

static void open_action_list(const PadConfig *cfg) {
    g_list_open = 1;
    g_focused = 1;
    g_selected = 0;
    g_scroll = 0;
    g_have_prev = 0;
    g_listening_action = -1;
    refresh_view_locked(cfg, "Select an action. Confirm listens for 5 seconds.");
}

static void close_action_list(const PadConfig *cfg) {
    g_list_open = 0;
    g_focused = 0;
    g_listening_action = -1;
    memset(&g_capture, 0, sizeof(g_capture));
    refresh_view_locked(cfg, "");
}

static void handle_entry(const PadConfig *cfg, const PadState *pad, int have_pad) {
    int mouse_now = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    int stick_now = have_pad && (pad->buttons & XINPUT_GAMEPAD_RIGHT_THUMB);
    int stick_was = g_have_prev && (g_prev.buttons & XINPUT_GAMEPAD_RIGHT_THUMB);
    int confirm_now = have_pad && bind_is_down(cfg, ACT_CONFIRM, BTN_A, pad);
    int cancel_now = have_pad && bind_is_down(cfg, ACT_CANCEL, BTN_B, pad);
    int confirm_was = g_have_prev && bind_is_down(cfg, ACT_CONFIRM, BTN_A, &g_prev);
    int cancel_was = g_have_prev && bind_is_down(cfg, ACT_CANCEL, BTN_B, &g_prev);

    if (mouse_now && !g_mouse_was && mouse_on_entry()) {
        open_action_list(cfg);
        g_mouse_was = mouse_now;
        if (have_pad) {
            g_prev = *pad;
            g_have_prev = 1;
        }
        return;
    }
    g_mouse_was = mouse_now;

    if (stick_now && !stick_was) {
        g_focused = 1;
        refresh_view_locked(cfg, "Confirm opens Controller Actions.");
    } else if (g_focused && cancel_now && !cancel_was) {
        g_focused = 0;
        refresh_view_locked(cfg, "");
    } else if (g_focused && confirm_now && !confirm_was) {
        open_action_list(cfg);
    } else if ((GetAsyncKeyState(VK_RETURN) & 1) && mouse_on_entry()) {
        open_action_list(cfg);
    } else {
        refresh_view_locked(cfg, g_focused ? "Confirm opens Controller Actions." : "");
    }

    if (have_pad) {
        g_prev = *pad;
        g_have_prev = 1;
    } else {
        g_have_prev = 0;
    }
}

static void handle_menu(const PadConfig *cfg, const PadState *pad, int have_pad) {
    DWORD now = GetTickCount();
    int confirm_now;
    int cancel_now;
    int confirm_was;
    int cancel_was;
    int up_now;
    int down_now;
    char status[160];

    if (!have_pad) {
        g_have_prev = 0;
        refresh_view_locked(cfg, "No controller detected. Connect the pad the game is using.");
        return;
    }
    if (!g_have_prev) {
        g_prev = *pad;
        g_have_prev = 1;
    }

    if (GetAsyncKeyState(VK_ESCAPE) & 1) {
        if (g_listening_action >= 0) {
            finish_listen("Binding cancelled.");
        } else {
            close_action_list(cfg);
            g_prev = *pad;
            return;
        }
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

    if (cancel_now && !cancel_was) {
        close_action_list(cfg);
        g_prev = *pad;
        return;
    }
    if ((up_now || down_now) && now - g_repeat_tick >= 160) {
        if (up_now) {
            g_selected = g_selected > 0 ? g_selected - 1 : PAD_ACT_COUNT - 1;
        } else {
            g_selected = g_selected + 1 < PAD_ACT_COUNT ? g_selected + 1 : 0;
        }
        ensure_selection_visible();
        g_repeat_tick = now;
    }
    if (!up_now && !down_now) {
        g_repeat_tick = 0;
    }
    if (confirm_now && !confirm_was) {
        g_listening_action = g_selected;
        pad_capture_start(&g_capture, cfg->trigger_threshold);
        refresh_view_locked(cfg, "Release the controller, then press the new binding.");
        g_prev = *pad;
        return;
    }

    if (g_view.status[0] == 0 || strcmp(g_view.status, "Select an action. Confirm listens for 5 seconds.") == 0) {
        refresh_view_locked(cfg, "Select an action. Confirm listens for 5 seconds.");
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
        if (g_texture) {
            IDirect3DTexture9_Release(g_texture);
            g_texture = NULL;
        }
        if (FAILED(IDirect3DDevice9_CreateTexture(device, PANEL_W, PANEL_H, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                                                  &g_texture, NULL))) {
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
    font = CreateFontA(22, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
    old_font = (HFONT)SelectObject(memory, font);
    SetBkMode(memory, TRANSPARENT);
    if (!view.list_open) {
        fill_rect((unsigned char *)bits, PANEL_W * 4, 0, 0, ENTRY_W, ENTRY_H, view.focused ? 46 : 36,
                  view.focused ? 72 : 58, view.focused ? 92 : 74, 245);
        SetTextColor(memory, view.focused ? RGB(255, 236, 190) : RGB(236, 214, 164));
        TextOutA(memory, 16, 9, "Controller Actions", 18);
        SetTextColor(memory, RGB(196, 186, 160));
        TextOutA(memory, 250, 11, "Right stick", 11);
    } else {
        fill_rect((unsigned char *)bits, PANEL_W * 4, 0, 0, PANEL_W, PANEL_H, 18, 16, 14, 230);
        fill_rect((unsigned char *)bits, PANEL_W * 4, 0, 0, PANEL_W, 78, 28, 24, 20, 245);
        SetTextColor(memory, RGB(236, 214, 164));
        rect.left = 18;
        rect.top = 10;
        rect.right = PANEL_W - 18;
        rect.bottom = 36;
        DrawTextA(memory, "System Config  >  Input", -1, &rect, DT_LEFT | DT_SINGLELINE);
        rect.top = 38;
        rect.bottom = 68;
        DrawTextA(memory, "Controller Actions", -1, &rect, DT_LEFT | DT_SINGLELINE);

        for (row = 0; row < MENU_ROWS; row++) {
            int action = view.scroll + row;
            char line[96];
            if (action >= PAD_ACT_COUNT) {
                break;
            }
            if (action == view.selected) {
                fill_rect((unsigned char *)bits, PANEL_W * 4, 12, 88 + row * 28, PANEL_W - 24, 26, 48, 42, 28, 255);
            }
            snprintf(line, sizeof(line), "%s", pad_action_label(action));
            SetTextColor(memory, action == view.selected ? RGB(255, 236, 190) : RGB(220, 214, 200));
            TextOutA(memory, 24, 90 + row * 28, line, (int)strlen(line));
            TextOutA(memory, 300, 90 + row * 28, view.binds[action], (int)strlen(view.binds[action]));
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
        struct Vertex {
            float x, y, z, rhw;
            DWORD color;
            float u, v;
        } quad[4];
        IDirect3DDevice9_GetViewport(device, &viewport);
        if (!view.list_open) {
            float draw_w = (float)ENTRY_W;
            float draw_h = (float)ENTRY_H;
            left = (float)viewport.Width * 0.38f;
            top = (float)viewport.Height * 0.68f;
            if (left + draw_w > (float)viewport.Width - 16.0f) {
                left = (float)viewport.Width - draw_w - 16.0f;
            }
            if (left < 16.0f) {
                left = 16.0f;
            }
            g_entry_left = left;
            g_entry_top = top;
            quad[0] = (struct Vertex){left, top, 0, 1, 0xFFFFFFFF, 0, 0};
            quad[1] = (struct Vertex){left + draw_w, top, 0, 1, 0xFFFFFFFF, draw_w / (float)PANEL_W, 0};
            quad[2] = (struct Vertex){left, top + draw_h, 0, 1, 0xFFFFFFFF, 0, draw_h / (float)PANEL_H};
            quad[3] = (struct Vertex){left + draw_w, top + draw_h, 0, 1, 0xFFFFFFFF, draw_w / (float)PANEL_W,
                                      draw_h / (float)PANEL_H};
        } else {
            left = (float)viewport.Width - PANEL_W - 36.0f;
            top = 48.0f;
            if (left < 16.0f) {
                left = 16.0f;
            }
            quad[0] = (struct Vertex){left, top, 0, 1, 0xFFFFFFFF, 0, 0};
            quad[1] = (struct Vertex){left + PANEL_W, top, 0, 1, 0xFFFFFFFF, 1, 0};
            quad[2] = (struct Vertex){left, top + PANEL_H, 0, 1, 0xFFFFFFFF, 0, 1};
            quad[3] = (struct Vertex){left + PANEL_W, top + PANEL_H, 0, 1, 0xFFFFFFFF, 1, 1};
        }
        IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)g_texture);
        IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHABLENDENABLE, TRUE);
        IDirect3DDevice9_SetRenderState(device, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        IDirect3DDevice9_SetRenderState(device, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, FALSE);
        IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);
        IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
        IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
        IDirect3DDevice9_SetTexture(device, 0, NULL);
    }
}

static HRESULT WINAPI hook_end_scene(IDirect3DDevice9 *device) {
    int visible;
    EnterCriticalSection(&g_lock);
    visible = g_view.visible;
    LeaveCriticalSection(&g_lock);
    if (device && visible) {
        D3DDEVICE_CREATION_PARAMETERS created;
        if (SUCCEEDED(IDirect3DDevice9_GetCreationParameters(device, &created))) {
            g_game_window = created.hFocusWindow;
        }
        draw_panel(device);
        if (!g_logged_draw) {
            log_line("controller actions entry drawn");
            g_logged_draw = 1;
        }
    }
    return g_end_scene(device);
}

static HRESULT WINAPI hook_reset(IDirect3DDevice9 *device, D3DPRESENT_PARAMETERS *params) {
    if (g_texture) {
        IDirect3DTexture9_Release(g_texture);
        g_texture = NULL;
        g_texture_device = NULL;
    }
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

static int install_d3d_hook(void) {
    WNDCLASSA wc;
    HWND window;
    IDirect3D9 *d3d;
    IDirect3DDevice9 *device = NULL;
    D3DPRESENT_PARAMETERS pp;
    void **vtable;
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
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "DDOPadBindD3D";
    RegisterClassA(&wc);
    window = CreateWindowA(wc.lpszClassName, "", WS_OVERLAPPED, 0, 0, 32, 32, NULL, NULL, wc.hInstance, NULL);
    if (!window) {
        return 0;
    }
    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d3d) {
        DestroyWindow(window);
        return 0;
    }
    memset(&pp, 0, sizeof(pp));
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow = window;
    if (FAILED(IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
                                       D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &device)) ||
        !device) {
        IDirect3D9_Release(d3d);
        DestroyWindow(window);
        return 0;
    }
    vtable = *(void ***)device;
    patch_vtable(vtable, 42, (void *)hook_end_scene, (void **)&g_end_scene);
    patch_vtable(vtable, 16, (void *)hook_reset, (void **)&g_reset);
    IDirect3DDevice9_Release(device);
    IDirect3D9_Release(d3d);
    DestroyWindow(window);
    g_draw_ready = g_end_scene && g_reset;
    if (g_draw_ready) {
        log_line("controller actions menu ready");
    }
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
    while (!g_draw_ready) {
        install_d3d_hook();
        if (!g_dinput_create) {
            HMODULE dinput = GetModuleHandleA("dinput8.dll");
            if (dinput && !g_dinput_create) {
                g_dinput_create = (DirectInput8CreateFn)GetProcAddress(dinput, "DirectInput8Create");
            }
            patch_iat("dinput8.dll", "DirectInput8Create", (void *)hook_dinput_create, (void **)&g_dinput_create);
            patch_iat("DINPUT8.dll", "DirectInput8Create", (void *)hook_dinput_create, (void **)&g_dinput_create);
        }
        Sleep(200);
    }
    for (;;) {
        const PadConfig *cfg = pad_runtime_config();
        PadState pad;
        int have_pad;
        {
            int found = scan_input_captions();
            if (found >= 0) {
                EnterCriticalSection(&g_lock);
                if (found != SCREEN_INPUT) {
                    if (found == SCREEN_BLOCKED && !g_logged_blocked) {
                        log_line("key config or calibration screen open");
                        g_logged_blocked = 1;
                    }
                    g_input_screen = 0;
                    g_list_open = 0;
                    g_focused = 0;
                    g_listening_action = -1;
                    refresh_view_locked(cfg, "");
                } else if (!g_input_screen) {
                    g_input_screen = 1;
                    g_list_open = 0;
                    g_focused = 0;
                    g_selected = 0;
                    g_scroll = 0;
                    g_have_prev = 0;
                    g_logged_blocked = 0;
                    if (!g_logged_screen) {
                        log_line("input calibration row found");
                        g_logged_screen = 1;
                    }
                    refresh_view_locked(cfg, "");
                }
                LeaveCriticalSection(&g_lock);
            }
        }

        EnterCriticalSection(&g_lock);
        if (g_input_screen && cfg) {
            have_pad = read_pad(&pad);
            g_view.pad_connected = have_pad;
            if (g_list_open) {
                handle_menu(cfg, &pad, have_pad);
            } else {
                handle_entry(cfg, &pad, have_pad);
            }
        }
        LeaveCriticalSection(&g_lock);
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
