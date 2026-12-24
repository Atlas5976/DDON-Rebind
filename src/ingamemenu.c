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

#define MENU_ROWS 12
#define PANEL_W 560
#define PANEL_H 520
#define ENTRY_W 460
#define ENTRY_H 44
#define SCAN_BUDGET_MS 180
#define SCREEN_SCANNING -1
#define SCREEN_NONE 0
#define SCREEN_INPUT 1
#define SCREEN_BLOCKED 2
#define DTI_KEY_MENU 0
#define DTI_KEY_GUI 1
#define DTI_CAL_MENU 2
#define DTI_CAL_GUI 3
#define DTI_OPTION 4
#define DTI_COUNT 5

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
static int g_logged_hide;
static int g_logged_blocked;
static float g_entry_left;
static float g_entry_top;
static int g_mouse_was;
static HWND g_game_window;

static EndSceneFn g_end_scene;
static PresentFn g_present;
static ResetFn g_reset;
static D3DCreateDeviceFn g_d3d_create_device;
static IDirect3DTexture9 *g_texture;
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

static const char *const k_calibration_captions[] = {"Calibration", "ボタンの配置", "キャリブレーション"};
static const char *const k_input_page_captions[] = {"Cursor Speed", "カーソル速度", "Camera Speed",
                                                    "マウスのカメラ回転速度", "Input Device", "操作デバイス",
                                                    "Mouse & Keyboard Settings", "マウス・キーボード操作設定"};
static const char *const k_blocked_captions[] = {"Button Calibration", "Check Buttons", "ボタンキャリブレーション",
                                                 "ボタン配置を確認してください", "Sorted by Current Key Config",
                                                 "現在の設定キー順"};
static const char *const k_dti_names[DTI_COUNT] = {"cMenuKeyConfig", "uGUIKeyConfig", "cMenuButtonCalibration",
                                                  "uGUICalibration", "uGUIOption"};

static uintptr_t g_scan_addr;
static int g_seen_calibration;
static int g_seen_input_page;
static int g_seen_blocked;
static unsigned g_input_kinds;
static uintptr_t g_dti[DTI_COUNT];
static int g_dti_ready;
static int g_menu_count[DTI_COUNT];
static int g_menu_peak[DTI_COUNT];
static int g_menu_base[DTI_COUNT];
static int g_menu_floor[DTI_COUNT];
static int g_menu_saw_drop[DTI_COUNT];
static int g_menu_seen;
static int g_input_captions;
static uintptr_t g_calibration_at[8];
static uintptr_t g_input_at[8];
static uintptr_t g_blocked_at[8];
static uintptr_t g_pass_calibration_at[8];
static uintptr_t g_pass_input_at[8];
static uintptr_t g_pass_blocked_at[8];
static int g_calibration_n;
static int g_input_n;
static int g_blocked_n;
static int g_pass_calibration_n;
static int g_pass_input_n;
static int g_pass_blocked_n;
static unsigned g_live_input_kinds;
static int g_raw_calibration;
static int g_raw_input;
static int g_scan_passes;
static DWORD g_menu_scan_tick;
static int g_last_calibration = -1;
static int g_last_input = -1;
static int g_last_screen = SCREEN_SCANNING;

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

static int caption_end(unsigned char ch) {
    return ch == 0 || caption_boundary(ch);
}

static int match_ascii(const unsigned char *buf, size_t size, size_t at, const char *text) {
    size_t n = strlen(text);
    size_t i;
    if (n == 0 || at + n > size) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (buf[at + i] != (unsigned char)text[i]) {
            return 0;
        }
    }
    if (at + n < size && !caption_end(buf[at + n])) {
        return 0;
    }
    if (at > 0 && !caption_boundary(buf[at - 1]) && buf[at - 1] != (unsigned char)n) {
        return 0;
    }
    return 1;
}

static int match_wide_utf8(const unsigned char *buf, size_t size, size_t at, const char *text) {
    wchar_t wide[64];
    int n;
    int i;
    if (!text || MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, 64) <= 1) {
        return 0;
    }
    n = 0;
    while (wide[n]) {
        n++;
    }
    if (at + (size_t)(n + 1) * 2 > size) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        wchar_t ch;
        memcpy(&ch, buf + at + (size_t)i * 2, 2);
        if (ch != wide[i]) {
            return 0;
        }
    }
    {
        wchar_t end = 1;
        memcpy(&end, buf + at + (size_t)n * 2, 2);
        if (end != 0 && !(end < 128 && caption_boundary((unsigned char)end))) {
            return 0;
        }
    }
    if (at >= 2) {
        wchar_t prev = 0;
        memcpy(&prev, buf + at - 2, 2);
        if (prev < 128 && !caption_boundary((unsigned char)prev) && prev != (wchar_t)n) {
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

static int caption_in_list(const unsigned char *buf, size_t size, size_t at, const char *const *list, int count) {
    int ncap;
    for (ncap = 0; ncap < count; ncap++) {
        if (match_ascii(buf, size, at, list[ncap]) || match_wide_utf8(buf, size, at, list[ncap])) {
            return 1;
        }
    }
    return 0;
}

static int caption_start(unsigned char ch) {
    return ch == 'C' || ch == 'I' || ch == 'M' || ch == 'B' || ch == 'S' || ch == 'c' || ch >= 0x80;
}

static int pointer_readable(uintptr_t address) {
    MEMORY_BASIC_INFORMATION mem;
    if (!address || !VirtualQuery((void *)address, &mem, sizeof(mem))) {
        return 0;
    }
    return mem.State == MEM_COMMIT && region_readable(mem.Protect);
}

static uintptr_t find_ascii_in_module(uintptr_t base, uintptr_t end, const char *text) {
    size_t n = strlen(text);
    uintptr_t at = base;
    while (at + n < end) {
        unsigned char buf[4096];
        size_t want = end - at;
        size_t i;
        if (want > sizeof(buf)) {
            want = sizeof(buf);
        }
        if (!ReadProcessMemory(GetCurrentProcess(), (void *)at, buf, want, NULL)) {
            at += 4096;
            continue;
        }
        for (i = 0; i + n < want; i++) {
            if (buf[i] == (unsigned char)text[0] && memcmp(buf + i, text, n) == 0 && buf[i + n] == 0 &&
                (i == 0 || buf[i - 1] == 0)) {
                return at + i;
            }
        }
        if (want < sizeof(buf)) {
            break;
        }
        at += want - n;
    }
    return 0;
}

static uintptr_t find_dti(uintptr_t base, uintptr_t end, uintptr_t name) {
    uintptr_t at = base;
    if (!name) {
        return 0;
    }
    while (at + 8 < end) {
        unsigned char buf[4096];
        size_t want = end - at;
        size_t i;
        if (want > sizeof(buf)) {
            want = sizeof(buf);
        }
        if (!ReadProcessMemory(GetCurrentProcess(), (void *)at, buf, want, NULL)) {
            at += 4096;
            continue;
        }
        for (i = 0; i + 8 <= want; i += 4) {
            uint32_t value = 0;
            uintptr_t candidate;
            uint32_t vtable = 0;
            memcpy(&value, buf + i, 4);
            if (value != (uint32_t)name) {
                continue;
            }
            candidate = at + i;
            if (candidate < base + 4) {
                continue;
            }
            candidate -= 4;
            if (!ReadProcessMemory(GetCurrentProcess(), (void *)candidate, &vtable, 4, NULL)) {
                continue;
            }
            if (pointer_readable(vtable)) {
                return candidate;
            }
        }
        if (want < sizeof(buf)) {
            break;
        }
        at += want - 4;
    }
    return 0;
}

static void discover_menu_dtis(void) {
    uintptr_t base;
    uintptr_t end;
    int i;
    int found = 0;
    if (g_dti_ready) {
        return;
    }
    module_range(GetModuleHandleA(NULL), &base, &end);
    if (end <= base) {
        return;
    }
    for (i = 0; i < DTI_COUNT; i++) {
        uintptr_t name = find_ascii_in_module(base, end, k_dti_names[i]);
        g_dti[i] = find_dti(base, end, name);
        if (g_dti[i]) {
            found++;
        }
    }
    g_dti_ready = 1;
    if (found) {
        char line[96];
        snprintf(line, sizeof(line), "menu type records found=%d", found);
        log_line(line);
    } else {
        log_line("menu type records not found");
    }
}

static void remember_caption(uintptr_t *slots, int *count, uintptr_t address) {
    int i;
    if (*count >= 8) {
        return;
    }
    for (i = 0; i < *count; i++) {
        if (slots[i] == address) {
            return;
        }
    }
    slots[(*count)++] = address;
}

static int caption_list_hit(const unsigned char *buf, size_t size, size_t at, const char *const *list, int count) {
    int ncap;
    for (ncap = 0; ncap < count; ncap++) {
        if (match_ascii(buf, size, at, list[ncap]) || match_wide_utf8(buf, size, at, list[ncap])) {
            return ncap;
        }
    }
    return -1;
}

static int input_page_open(int calibration, unsigned input_kinds) {
    int kinds = 0;
    unsigned bits = input_kinds;
    while (bits) {
        kinds += (int)(bits & 1u);
        bits >>= 1;
    }
    return (calibration && kinds >= 1) || kinds >= 2;
}

static void note_captions(const unsigned char *buf, size_t want, uintptr_t at) {
    size_t i;
    for (i = 0; i + 1 < want; i++) {
        int hit;
        if (buf[i] < 0x80 && !caption_start(buf[i])) {
            continue;
        }
        hit = caption_list_hit(buf, want, i, k_blocked_captions,
                               (int)(sizeof(k_blocked_captions) / sizeof(k_blocked_captions[0])));
        if (hit >= 0) {
            g_seen_blocked = 1;
            remember_caption(g_pass_blocked_at, &g_pass_blocked_n, at + i);
            remember_caption(g_blocked_at, &g_blocked_n, at + i);
        }
        if (caption_in_list(buf, want, i, k_calibration_captions,
                            (int)(sizeof(k_calibration_captions) / sizeof(k_calibration_captions[0])))) {
            g_seen_calibration = 1;
            g_raw_calibration++;
            remember_caption(g_pass_calibration_at, &g_pass_calibration_n, at + i);
            remember_caption(g_calibration_at, &g_calibration_n, at + i);
        }
        hit = caption_list_hit(buf, want, i, k_input_page_captions,
                               (int)(sizeof(k_input_page_captions) / sizeof(k_input_page_captions[0])));
        if (hit >= 0) {
            g_seen_input_page = 1;
            g_input_kinds |= 1u << hit;
            g_live_input_kinds |= 1u << hit;
            g_raw_input++;
            remember_caption(g_pass_input_at, &g_pass_input_n, at + i);
            remember_caption(g_input_at, &g_input_n, at + i);
        }
    }
}

static int caption_address_live(uintptr_t address, const char *const *list, int count) {
    unsigned char buf[96];
    size_t i;
    SIZE_T got = 0;
    if (!address || !ReadProcessMemory(GetCurrentProcess(), (void *)address, buf, sizeof(buf), &got) || got < 8) {
        return 0;
    }
    for (i = 0; i < (size_t)count; i++) {
        if (caption_in_list(buf, got, 0, &list[i], 1)) {
            return 1;
        }
    }
    return 0;
}

static int captions_live(const uintptr_t *slots, int count, const char *const *list, int list_count) {
    int i;
    for (i = 0; i < count; i++) {
        if (caption_address_live(slots[i], list, list_count)) {
            return 1;
        }
    }
    return 0;
}

static int input_captions_live(void) {
    int calibration = captions_live(g_calibration_at, g_calibration_n, k_calibration_captions,
                                    (int)(sizeof(k_calibration_captions) / sizeof(k_calibration_captions[0])));
    int input = captions_live(g_input_at, g_input_n, k_input_page_captions,
                              (int)(sizeof(k_input_page_captions) / sizeof(k_input_page_captions[0])));
    if (captions_live(g_blocked_at, g_blocked_n, k_blocked_captions,
                      (int)(sizeof(k_blocked_captions) / sizeof(k_blocked_captions[0])))) {
        return 0;
    }
    return input_page_open(calibration, input ? g_live_input_kinds : 0);
}

static void keep_live_captions(void) {
    memcpy(g_calibration_at, g_pass_calibration_at, sizeof(g_calibration_at));
    memcpy(g_input_at, g_pass_input_at, sizeof(g_input_at));
    memcpy(g_blocked_at, g_pass_blocked_at, sizeof(g_blocked_at));
    g_calibration_n = g_pass_calibration_n;
    g_input_n = g_pass_input_n;
    g_blocked_n = g_pass_blocked_n;
    g_live_input_kinds = g_input_kinds;
}

static void note_menu_objects(const unsigned char *buf, size_t want, uintptr_t at) {
    size_t i;
    int slot;
    if (!g_dti_ready) {
        return;
    }
    for (i = 0; i + 4 <= want; i += 4) {
        uint32_t value = 0;
        memcpy(&value, buf + i, 4);
        if (!value) {
            continue;
        }
        for (slot = 0; slot < DTI_COUNT; slot++) {
            if (g_dti[slot] && value == (uint32_t)g_dti[slot]) {
                g_menu_count[slot]++;
            }
        }
    }
    (void)at;
}

static void observe_menu_counts(void) {
    int slot;
    for (slot = 0; slot < DTI_COUNT; slot++) {
        if (!g_menu_seen) {
            g_menu_base[slot] = g_menu_count[slot];
            g_menu_floor[slot] = g_menu_count[slot];
        }
        if (g_menu_count[slot] > g_menu_peak[slot]) {
            g_menu_peak[slot] = g_menu_count[slot];
        }
        if (g_menu_seen && g_menu_count[slot] < g_menu_peak[slot]) {
            g_menu_saw_drop[slot] = 1;
            if (g_menu_count[slot] < g_menu_floor[slot]) {
                g_menu_floor[slot] = g_menu_count[slot];
            }
        }
    }
    g_menu_seen = 1;
}

static int menu_is_open(int slot) {
    if (!g_dti[slot] || !g_menu_seen) {
        return 0;
    }
    if (g_menu_saw_drop[slot]) {
        return g_menu_count[slot] > g_menu_floor[slot];
    }
    return g_menu_count[slot] > g_menu_base[slot];
}

/* Input category is open when its labels are on the heap. Key Config and Calibration hide while those screens are live. */
static int scan_input_captions(void) {
    SYSTEM_INFO info;
    uintptr_t limit;
    DWORD started = GetTickCount();
    uintptr_t game_base;
    uintptr_t game_end;
    uintptr_t self_base;
    uintptr_t self_end;
    uintptr_t stack_base;
    uintptr_t stack_end;
    HMODULE self = NULL;
    MEMORY_BASIC_INFORMATION stack_mem;
    unsigned char stack_marker = 0;

    discover_menu_dtis();
    module_range(GetModuleHandleA(NULL), &game_base, &game_end);
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)ingamemenu_start, &self);
    module_range(self, &self_base, &self_end);
    stack_base = 0;
    stack_end = 0;
    if (VirtualQuery(&stack_marker, &stack_mem, sizeof(stack_mem)) && stack_mem.AllocationBase) {
        uintptr_t cursor = (uintptr_t)stack_mem.AllocationBase;
        stack_base = cursor;
        stack_end = cursor;
        while (VirtualQuery((void *)cursor, &stack_mem, sizeof(stack_mem)) &&
               (uintptr_t)stack_mem.AllocationBase == stack_base) {
            uintptr_t next = (uintptr_t)stack_mem.BaseAddress + stack_mem.RegionSize;
            if (next <= cursor) {
                break;
            }
            stack_end = next;
            cursor = next;
        }
    }

    GetSystemInfo(&info);
    limit = (uintptr_t)info.lpMaximumApplicationAddress;
    if (g_scan_addr < (uintptr_t)info.lpMinimumApplicationAddress) {
        int slot;
        g_scan_addr = (uintptr_t)info.lpMinimumApplicationAddress;
        g_seen_calibration = 0;
        g_seen_input_page = 0;
        g_seen_blocked = 0;
        g_input_kinds = 0;
        g_raw_calibration = 0;
        g_raw_input = 0;
        g_pass_calibration_n = 0;
        g_pass_input_n = 0;
        g_pass_blocked_n = 0;
        for (slot = 0; slot < DTI_COUNT; slot++) {
            g_menu_count[slot] = 0;
        }
    }

    while (g_scan_addr < limit && GetTickCount() - started < SCAN_BUDGET_MS) {
        MEMORY_BASIC_INFORMATION mem;
        uintptr_t region_end;
        if (!VirtualQuery((void *)g_scan_addr, &mem, sizeof(mem))) {
            g_scan_addr = (g_scan_addr + 0x1000u) & ~(uintptr_t)0xFFFu;
            if (g_scan_addr == 0) {
                g_scan_addr = limit;
            }
            continue;
        }
        region_end = (uintptr_t)mem.BaseAddress + mem.RegionSize;
        if (region_end <= g_scan_addr) {
            g_scan_addr = (g_scan_addr + 0x1000u) & ~(uintptr_t)0xFFFu;
            if (g_scan_addr == 0) {
                g_scan_addr = limit;
            }
            continue;
        }
        if (mem.State == MEM_COMMIT && region_readable(mem.Protect) &&
            !range_overlaps((uintptr_t)mem.BaseAddress, region_end, game_base, game_end) &&
            !range_overlaps((uintptr_t)mem.BaseAddress, region_end, self_base, self_end) &&
            !range_overlaps((uintptr_t)mem.BaseAddress, region_end, stack_base, stack_end)) {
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
                    at += 0x1000u;
                    continue;
                }
                note_captions(buf, want, at);
                note_menu_objects(buf, want, at);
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
        int hidden;
        /* The real Input page can show these captions while the Options type count stays 0. */
        g_input_captions = input_page_open(g_seen_calibration, g_input_kinds);
        observe_menu_counts();
        keep_live_captions();
        hidden = g_seen_blocked || menu_is_open(DTI_KEY_MENU) || menu_is_open(DTI_KEY_GUI) ||
                 menu_is_open(DTI_CAL_MENU) || menu_is_open(DTI_CAL_GUI);
        if (hidden) {
            screen = SCREEN_BLOCKED;
        } else if (g_input_captions) {
            screen = SCREEN_INPUT;
        }
        g_scan_passes++;
        if (screen != g_last_screen || g_seen_calibration != g_last_calibration || g_seen_input_page != g_last_input) {
            char line[240];
            snprintf(line, sizeof(line),
                     "menu markers calibration=%d input=%d kinds=%u rawcal=%d rawinput=%d keyconfig=%d calibration_menu=%d option=%d screen=%d pass=%d",
                     g_seen_calibration, g_seen_input_page, g_input_kinds, g_raw_calibration, g_raw_input,
                     g_menu_count[DTI_KEY_MENU] + g_menu_count[DTI_KEY_GUI],
                     g_menu_count[DTI_CAL_MENU] + g_menu_count[DTI_CAL_GUI], g_menu_count[DTI_OPTION], screen,
                     g_scan_passes);
            log_line(line);
            g_last_screen = screen;
            g_last_calibration = g_seen_calibration;
            g_last_input = g_seen_input_page;
        }
        if (screen == SCREEN_NONE && !g_input_captions && !g_logged_miss) {
            log_line("system config input captions not found");
            g_logged_miss = 1;
        }
        g_scan_addr = 0;
        return screen;
    }
    if (GetTickCount() - g_menu_scan_tick >= 2000) {
        char line[96];
        snprintf(line, sizeof(line), "menu scan at=%08lX pass=%d", (unsigned long)g_scan_addr, g_scan_passes);
        log_line(line);
        g_menu_scan_tick = GetTickCount();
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
    if (!view.list_open) {
        fill_rect((unsigned char *)bits, PANEL_W * 4, 0, 0, ENTRY_W, ENTRY_H, 28, 46, 78, 255);
        fill_rect((unsigned char *)bits, PANEL_W * 4, 2, 2, ENTRY_W - 4, ENTRY_H - 4, view.focused ? 36 : 24,
                  view.focused ? 78 : 58, view.focused ? 118 : 92, 255);
        SetTextColor(memory, view.focused ? RGB(255, 244, 210) : RGB(244, 226, 176));
        TextOutA(memory, 16, 10, "Controller Actions", 18);
        SetTextColor(memory, RGB(214, 204, 176));
        TextOutA(memory, 280, 12, "Right stick", 11);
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
            left = (float)viewport.Width * 0.34f;
            top = (float)viewport.Height * 0.72f;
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
            IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)g_texture);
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
            IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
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
    if (!visible) {
        if (g_logged_draw && !g_logged_hide) {
            log_line("controller actions entry hidden");
            g_logged_hide = 1;
        }
        g_logged_draw = 0;
        return;
    }
    if (!device || g_drew_frame) {
        return;
    }
    g_logged_hide = 0;
    {
        D3DDEVICE_CREATION_PARAMETERS created;
        if (SUCCEEDED(IDirect3DDevice9_GetCreationParameters(device, &created))) {
            g_game_window = created.hFocusWindow;
        }
    }
    draw_panel(device);
    g_drew_frame = 1;
    if (!g_logged_draw) {
        log_line("controller actions entry drawn");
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
        {
            int found = scan_input_captions();
            if (g_input_screen && !input_captions_live()) {
                found = SCREEN_NONE;
            } else if (found < 0 && input_page_open(g_seen_calibration, g_input_kinds) && !g_seen_blocked) {
                found = SCREEN_INPUT;
            }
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
