#include "gamehook.h"

#include "keytable.h"

#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MAX_TABLES 16
#define MAX_PAD_TABLES 8
#define MAX_VTABLES 4

typedef uint32_t(__attribute__((thiscall)) *PadBtnFn)(void *self);

typedef struct FoundTable {
    uintptr_t pointers;
    KeyLayout layout;
    KeyEntrySnap original[KEY_TABLE_LEN];
} FoundTable;

typedef struct FoundPad {
    uintptr_t setting;
    uint32_t original[PAD_SETTING_COUNT];
} FoundPad;

typedef struct FoundVtable {
    uintptr_t vtable;
    int decide_slot;
    int cancel_slot;
    PadBtnFn decide_fn;
    PadBtnFn cancel_fn;
} FoundVtable;

static PadConfig g_cfg;
static CRITICAL_SECTION g_lock;
static int g_lock_ready;
static char g_log_path[MAX_PATH];
static HANDLE g_thread;
static volatile LONG g_stop;
static FoundTable g_tables[MAX_TABLES];
static int g_table_count;
static FoundPad g_pads[MAX_PAD_TABLES];
static int g_pad_count;
static FoundVtable g_vtables[MAX_VTABLES];
static int g_vtable_count;
static KeyMasks g_masks;
static int g_masks_ready;
static uint32_t g_decide_mask;
static uint32_t g_cancel_mask;
static int g_logged_wait;
static int g_logged_ready;

static int readable_protect(DWORD protect) {
    protect &= 0xFF;
    return protect == PAGE_READONLY || protect == PAGE_READWRITE || protect == PAGE_WRITECOPY ||
           protect == PAGE_EXECUTE_READ || protect == PAGE_EXECUTE_READWRITE ||
           protect == PAGE_EXECUTE_WRITECOPY;
}

static int region_readable(uintptr_t addr, size_t size) {
    MEMORY_BASIC_INFORMATION info;
    uintptr_t end = addr + size;
    if (addr == 0 || end < addr) {
        return 0;
    }
    while (addr < end) {
        if (!VirtualQuery((void *)addr, &info, sizeof(info))) {
            return 0;
        }
        if (info.State != MEM_COMMIT || (info.Protect & PAGE_GUARD) || !readable_protect(info.Protect)) {
            return 0;
        }
        addr = (uintptr_t)info.BaseAddress + info.RegionSize;
    }
    return 1;
}

static int mem_read(void *ctx, uintptr_t addr, void *dst, size_t size) {
    (void)ctx;
    if (!region_readable(addr, size)) {
        return 0;
    }
    memcpy(dst, (const void *)addr, size);
    return 1;
}

static int mem_write(void *ctx, uintptr_t addr, const void *src, size_t size) {
    DWORD old_protect;
    (void)ctx;
    if (!region_readable(addr, size)) {
        return 0;
    }
    if (!VirtualProtect((void *)addr, size, PAGE_EXECUTE_READWRITE, &old_protect)) {
        if (!VirtualProtect((void *)addr, size, PAGE_READWRITE, &old_protect)) {
            return 0;
        }
    }
    memcpy((void *)addr, src, size);
    VirtualProtect((void *)addr, size, old_protect, &old_protect);
    return 1;
}

static KeyMem g_mem = {mem_read, mem_write, NULL};

static void log_line(const char *text) {
    FILE *file;
    if (!g_log_path[0]) {
        return;
    }
    file = fopen(g_log_path, "ab");
    if (!file) {
        return;
    }
    fprintf(file, "%s\r\n", text);
    fclose(file);
}

static int already_have_table(uintptr_t pointers) {
    int i;
    for (i = 0; i < g_table_count; i++) {
        if (g_tables[i].pointers == pointers) {
            return 1;
        }
    }
    return 0;
}

static void snapshot_table(FoundTable *table) {
    int kb;
    for (kb = 0; kb < KEY_TABLE_LEN; kb++) {
        uint32_t object = 0;
        memset(&table->original[kb], 0, sizeof(table->original[kb]));
        if (mem_read(NULL, table->pointers + (uintptr_t)kb * 4u, &object, sizeof(object)) && object) {
            key_read_entry(&g_mem, object, &table->layout, &table->original[kb]);
        }
    }
}

static void consider_pointers(uintptr_t pointers) {
    int count = 0;
    const KeyLayout *layouts = key_layout_candidates(&count);
    int i;
    if (g_table_count >= MAX_TABLES || already_have_table(pointers)) {
        return;
    }
    for (i = 0; i < count; i++) {
        if (!key_table_valid(&g_mem, pointers, &layouts[i])) {
            continue;
        }
        g_tables[g_table_count].pointers = pointers;
        g_tables[g_table_count].layout = layouts[i];
        snapshot_table(&g_tables[g_table_count]);
        g_table_count++;
        return;
    }
}

static void scan_key_tables(void) {
    uintptr_t addr = 0x10000;
    MEMORY_BASIC_INFORMATION info;
    while (addr < 0x7FFF0000u && VirtualQuery((void *)addr, &info, sizeof(info))) {
        uintptr_t base = (uintptr_t)info.BaseAddress;
        uintptr_t end = base + info.RegionSize;
        if (info.State == MEM_COMMIT && !(info.Protect & PAGE_GUARD) && readable_protect(info.Protect) &&
            info.RegionSize >= 16) {
            uintptr_t cursor;
            for (cursor = (base + 3u) & ~(uintptr_t)3u; cursor + 16 <= end; cursor += 4) {
                uint32_t length = *(uint32_t *)cursor;
                uint32_t pointers;
                if (length != KEY_TABLE_LEN) {
                    continue;
                }
                pointers = *(uint32_t *)(cursor + 12);
                if (pointers < 0x10000 || (pointers & 3u)) {
                    continue;
                }
                consider_pointers(pointers);
                if (g_table_count >= MAX_TABLES) {
                    return;
                }
            }
        }
        if (end <= addr) {
            break;
        }
        addr = end;
    }
}

static int already_have_pad(uintptr_t setting) {
    int i;
    for (i = 0; i < g_pad_count; i++) {
        if (g_pads[i].setting == setting) {
            return 1;
        }
    }
    return 0;
}

static void scan_pad_tables(void) {
    uintptr_t addr = 0x10000;
    MEMORY_BASIC_INFORMATION info;
    if (!g_masks_ready) {
        return;
    }
    while (addr < 0x7FFF0000u && VirtualQuery((void *)addr, &info, sizeof(info))) {
        uintptr_t base = (uintptr_t)info.BaseAddress;
        uintptr_t end = base + info.RegionSize;
        size_t bytes = PAD_SETTING_COUNT * sizeof(uint32_t);
        if (info.State == MEM_COMMIT && !(info.Protect & PAGE_GUARD) && readable_protect(info.Protect) &&
            info.RegionSize >= bytes) {
            uintptr_t cursor;
            for (cursor = (base + 3u) & ~(uintptr_t)3u; cursor + bytes <= end; cursor += 4) {
                uint32_t setting[PAD_SETTING_COUNT];
                if (g_pad_count >= MAX_PAD_TABLES) {
                    return;
                }
                memcpy(setting, (const void *)cursor, sizeof(setting));
                if (!pad_setting_matches(setting, &g_masks) || already_have_pad(cursor)) {
                    continue;
                }
                g_pads[g_pad_count].setting = cursor;
                memcpy(g_pads[g_pad_count].original, setting, sizeof(setting));
                g_pad_count++;
            }
        }
        if (end <= addr) {
            break;
        }
        addr = end;
    }
}

static int executable_ptr(uintptr_t addr) {
    MEMORY_BASIC_INFORMATION info;
    DWORD protect;
    if (!VirtualQuery((void *)addr, &info, sizeof(info)) || info.State != MEM_COMMIT) {
        return 0;
    }
    protect = info.Protect & 0xFF;
    return protect == PAGE_EXECUTE || protect == PAGE_EXECUTE_READ ||
           protect == PAGE_EXECUTE_READWRITE || protect == PAGE_EXECUTE_WRITECOPY;
}

static int short_getter(uintptr_t fn) {
    unsigned char bytes[24];
    int i;
    if (!executable_ptr(fn) || !region_readable(fn, sizeof(bytes))) {
        return 0;
    }
    memcpy(bytes, (const void *)fn, sizeof(bytes));
    for (i = 0; i < (int)sizeof(bytes); i++) {
        if (bytes[i] == 0xC3 || bytes[i] == 0xC2) {
            return 1;
        }
        if (bytes[i] == 0xE8 || bytes[i] == 0xE9 || bytes[i] == 0xFF) {
            return 0;
        }
    }
    return 0;
}

static uint32_t call_getter(PadBtnFn fn, void *self) {
    uint32_t value = 0;
    if (!fn || !self) {
        return 0;
    }
    value = fn(self);
    return value;
}

static uint32_t __attribute__((thiscall)) hook_decide(void *self) {
    (void)self;
    return g_decide_mask;
}

static uint32_t __attribute__((thiscall)) hook_cancel(void *self) {
    (void)self;
    return g_cancel_mask;
}

static void hook_vtable(uintptr_t object, uint32_t decide_now, uint32_t cancel_now) {
    uint32_t vtable = 0;
    int slot;
    int decide_slot = -1;
    int cancel_slot = -1;
    int i;
    if (!mem_read(NULL, object, &vtable, sizeof(vtable)) || !executable_ptr(vtable)) {
        return;
    }
    for (i = 0; i < g_vtable_count; i++) {
        if (g_vtables[i].vtable == vtable) {
            return;
        }
    }
    if (g_vtable_count >= MAX_VTABLES || !region_readable(vtable, 48 * sizeof(uint32_t))) {
        return;
    }
    for (slot = 0; slot < 40; slot++) {
        uint32_t fn = 0;
        uint32_t value;
        if (!mem_read(NULL, (uintptr_t)vtable + (uintptr_t)slot * 4u, &fn, sizeof(fn))) {
            break;
        }
        if (!short_getter(fn)) {
            continue;
        }
        value = call_getter((PadBtnFn)(uintptr_t)fn, (void *)object);
        if (value == decide_now && decide_slot < 0) {
            decide_slot = slot;
        } else if (value == cancel_now && cancel_slot < 0 && value != decide_now) {
            cancel_slot = slot;
        }
    }
    if (decide_slot < 0 || cancel_slot < 0) {
        return;
    }
    g_vtables[g_vtable_count].vtable = vtable;
    g_vtables[g_vtable_count].decide_slot = decide_slot;
    g_vtables[g_vtable_count].cancel_slot = cancel_slot;
    {
        uint32_t decide_fn = 0;
        uint32_t cancel_fn = 0;
        uint32_t hook_decide_addr = (uint32_t)(uintptr_t)hook_decide;
        uint32_t hook_cancel_addr = (uint32_t)(uintptr_t)hook_cancel;
        mem_read(NULL, vtable + (uintptr_t)decide_slot * 4u, &decide_fn, 4);
        mem_read(NULL, vtable + (uintptr_t)cancel_slot * 4u, &cancel_fn, 4);
        g_vtables[g_vtable_count].decide_fn = (PadBtnFn)(uintptr_t)decide_fn;
        g_vtables[g_vtable_count].cancel_fn = (PadBtnFn)(uintptr_t)cancel_fn;
        mem_write(NULL, vtable + (uintptr_t)decide_slot * 4u, &hook_decide_addr, 4);
        mem_write(NULL, vtable + (uintptr_t)cancel_slot * 4u, &hook_cancel_addr, 4);
    }
    g_vtable_count++;
}

static void find_decide_hooks(void) {
    int i;
    if (!g_masks_ready) {
        return;
    }
    for (i = 0; i < g_pad_count; i++) {
        uintptr_t setting = g_pads[i].setting;
        uintptr_t cpad;
        int delta;
        uint32_t decide_now = g_pads[i].original[0];
        uint32_t cancel_now = g_pads[i].original[1];
        /* cPadInfo is 772 bytes and mPadSetting sits 236 bytes before the end. */
        if (setting < 536) {
            continue;
        }
        cpad = setting - 536;
        for (delta = 0; delta <= 96; delta += 4) {
            uintptr_t object;
            if (cpad < (uintptr_t)(4216 + delta)) {
                break;
            }
            object = cpad - (uintptr_t)(4216 + delta);
            hook_vtable(object, decide_now, cancel_now);
            if (g_vtable_count > 0) {
                break;
            }
        }
    }
}

static void refresh_override_masks(const PadConfig *cfg) {
    if (!g_masks_ready) {
        return;
    }
    if (!cfg->enabled) {
        g_decide_mask = g_masks.button[BTN_B];
        g_cancel_mask = g_masks.button[BTN_A];
        if (g_pad_count > 0) {
            g_decide_mask = g_pads[0].original[0];
            g_cancel_mask = g_pads[0].original[1];
        }
        return;
    }
    if (!pad_chord_is_keep(cfg->bind[ACT_CONFIRM].chord[0])) {
        g_decide_mask = pad_chord_mask(cfg->bind[ACT_CONFIRM].chord[0], &g_masks);
    }
    if (!pad_chord_is_keep(cfg->bind[ACT_CANCEL].chord[0])) {
        g_cancel_mask = pad_chord_mask(cfg->bind[ACT_CANCEL].chord[0], &g_masks);
    }
}

static void apply_all(const PadConfig *cfg) {
    int i;
    refresh_override_masks(cfg);
    for (i = 0; i < g_table_count; i++) {
        if (!key_table_valid(&g_mem, g_tables[i].pointers, &g_tables[i].layout)) {
            continue;
        }
        key_apply_table(&g_mem, g_tables[i].pointers, &g_tables[i].layout, &g_masks, cfg, g_tables[i].original);
    }
    for (i = 0; i < g_pad_count; i++) {
        uint32_t setting[PAD_SETTING_COUNT];
        if (!region_readable(g_pads[i].setting, sizeof(setting))) {
            continue;
        }
        if (!cfg->enabled) {
            mem_write(NULL, g_pads[i].setting, g_pads[i].original, sizeof(g_pads[i].original));
            continue;
        }
        memcpy(setting, (const void *)g_pads[i].setting, sizeof(setting));
        pad_setting_apply(setting, &g_masks, cfg);
        mem_write(NULL, g_pads[i].setting, setting, sizeof(setting));
    }
}

static void discover(void) {
    char line[220];
    int i;
    if (!g_masks_ready) {
        scan_key_tables();
    }
    if (g_table_count > 0 && !g_masks_ready) {
        for (i = 0; i < g_table_count; i++) {
            if (!key_learn_masks(&g_mem, g_tables[i].pointers, &g_tables[i].layout, &g_masks)) {
                continue;
            }
            g_masks_ready = 1;
            snprintf(line, sizeof(line),
                     "learned masks A=%08lX B=%08lX X=%08lX Y=%08lX LB=%08lX LT=%08lX LB flag=%04X tables=%d",
                     (unsigned long)g_masks.button[BTN_A], (unsigned long)g_masks.button[BTN_B],
                     (unsigned long)g_masks.button[BTN_X], (unsigned long)g_masks.button[BTN_Y],
                     (unsigned long)g_masks.button[BTN_LB], (unsigned long)g_masks.button[BTN_LT],
                     g_masks.modifier_flag[BTN_LB], g_table_count);
            log_line(line);
            break;
        }
    }
    if (g_masks_ready && g_pad_count == 0) {
        scan_pad_tables();
        if (g_pad_count > 0) {
            snprintf(line, sizeof(line), "found %d pad setting tables", g_pad_count);
            log_line(line);
            find_decide_hooks();
            snprintf(line, sizeof(line), "confirm hooks=%d", g_vtable_count);
            log_line(line);
        }
    }
}

void gamehook_tick(void) {
    PadConfig cfg;
    if (!g_lock_ready) {
        return;
    }
    EnterCriticalSection(&g_lock);
    cfg = g_cfg;
    discover();
    if (g_masks_ready) {
        apply_all(&cfg);
        if (!g_logged_ready) {
            log_line("action bindings applied");
            g_logged_ready = 1;
        }
    } else if (!g_logged_wait) {
        log_line("waiting for the game action tables");
        g_logged_wait = 1;
    }
    LeaveCriticalSection(&g_lock);
}

static DWORD WINAPI worker(LPVOID param) {
    (void)param;
    while (!g_stop) {
        gamehook_tick();
        Sleep(100);
    }
    return 0;
}

void gamehook_set_config(const PadConfig *cfg) {
    if (!g_lock_ready || !cfg) {
        return;
    }
    EnterCriticalSection(&g_lock);
    g_cfg = *cfg;
    LeaveCriticalSection(&g_lock);
}

void gamehook_start(const char *log_path) {
    if (!g_lock_ready) {
        InitializeCriticalSection(&g_lock);
        g_lock_ready = 1;
        pad_config_defaults(&g_cfg);
    }
    if (log_path) {
        lstrcpynA(g_log_path, log_path, MAX_PATH);
    }
    log_line("addon loaded");
    if (!g_thread) {
        g_stop = 0;
        g_thread = CreateThread(NULL, 0, worker, NULL, 0, NULL);
        if (!g_thread) {
            log_line("could not start the action-table worker");
        }
    }
}

void gamehook_stop(void) {
    int i;
    g_stop = 1;
    if (g_thread) {
        WaitForSingleObject(g_thread, 1000);
        CloseHandle(g_thread);
        g_thread = NULL;
    }
    for (i = 0; i < g_vtable_count; i++) {
        uint32_t decide = (uint32_t)(uintptr_t)g_vtables[i].decide_fn;
        uint32_t cancel = (uint32_t)(uintptr_t)g_vtables[i].cancel_fn;
        mem_write(NULL, g_vtables[i].vtable + (uintptr_t)g_vtables[i].decide_slot * 4u, &decide, 4);
        mem_write(NULL, g_vtables[i].vtable + (uintptr_t)g_vtables[i].cancel_slot * 4u, &cancel, 4);
    }
}
