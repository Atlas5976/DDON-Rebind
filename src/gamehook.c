#include "gamehook.h"

#include "codesig.h"
#include "inputhook.h"
#include "keytable.h"
#ifndef PADBIND_LITE
#include "optionmenu.h"
#endif

#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MAX_TABLES 16
#define MAX_PAD_TABLES 8
#define TABLE_SETTLE_MS 500u

typedef struct FoundTable {
    uintptr_t pointers;
    KeyLayout layout;
    uint32_t objects[KEY_TABLE_LEN];
    KeyEntrySnap original[KEY_TABLE_LEN];
    KeyEntrySnap written[KEY_TABLE_LEN];
    uint8_t wrote[KEY_TABLE_LEN];
    DWORD changed_tick;
} FoundTable;

typedef struct FoundPad {
    uintptr_t setting;
    uint32_t original[PAD_SETTING_COUNT];
    uint32_t written[PAD_SETTING_COUNT];
    uint8_t wrote[PAD_SETTING_COUNT];
} FoundPad;

static PadConfig g_cfg;
static CRITICAL_SECTION g_lock;
static CRITICAL_SECTION g_pub_lock;
static int g_lock_ready;
static PadConfig g_pub_cfg;
static KeyMasks g_pub_masks;
static KeyEntrySnap g_pub_touch;
static ChordTable g_pub_chords;
static PadBind g_pub_defaults[PAD_ACT_COUNT];
static uint8_t g_pub_default_ready[PAD_ACT_COUNT];
static int g_pub_ready;
static char g_log_path[MAX_PATH];
static HANDLE g_thread;
static volatile LONG g_stop;
static FoundTable g_tables[MAX_TABLES];
static int g_table_count;
static FoundPad g_pads[MAX_PAD_TABLES];
static int g_pad_count;
static KeyMasks g_masks;
static int g_masks_ready;
static int g_logged_wait;
static int g_logged_ready;
static int g_logged_scan;
static int g_logged_learn;
static int g_scan_lines;
static int g_scan_length_hits;
static int g_scan_best_matches;
static int g_logged_hits;
static int g_logged_matches;
static int g_logged_tables;
static uintptr_t g_scan_top;
static uintptr_t g_scan_addr;
static int g_scan_phase;
static int g_header_passes;
static int g_logged_worker;
static int g_logged_scanning;
static DWORD g_scan_progress_tick;
static uintptr_t g_pad_addr;
static int g_logged_pad_scan;
static int g_logged_pads;
static int g_scan_done;
static int g_tables_at_pass;
static int g_rescanning;
static volatile uint32_t g_input_root;
static int g_logged_reject;
static int g_pad_done;
static int g_pads_at_pass;
static int g_pad_passes;
static int g_logged_interact;
static KeyEntrySnap g_touch_original;
static int g_touch_original_ready;
static uintptr_t g_game_base;
static uintptr_t g_game_end;
static int g_code_scanned;
static uintptr_t g_pad_ext_global;
static int g_logged_pad_direct;

static int readable_protect(DWORD protect) {
    protect &= 0xFF;
    return protect == PAGE_READONLY || protect == PAGE_READWRITE || protect == PAGE_WRITECOPY ||
           protect == PAGE_EXECUTE_READ || protect == PAGE_EXECUTE_READWRITE ||
           protect == PAGE_EXECUTE_WRITECOPY;
}

static int range_fits(uintptr_t cursor, uintptr_t end, size_t size) {
    return size <= end && cursor <= end - size;
}

static int safe_copy(uintptr_t addr, void *dst, size_t size) {
    SIZE_T got = 0;
    if (!addr || !dst || size == 0 || addr + size < addr) {
        return 0;
    }
    return ReadProcessMemory(GetCurrentProcess(), (LPCVOID)addr, dst, size, &got) && got == size;
}

static int mem_read(void *ctx, uintptr_t addr, void *dst, size_t size) {
    (void)ctx;
    return safe_copy(addr, dst, size);
}

static int region_private_writable(uintptr_t addr, size_t size) {
    MEMORY_BASIC_INFORMATION info;
    uintptr_t end = addr + size;
    if (addr == 0 || end < addr) {
        return 0;
    }
    while (addr < end) {
        uintptr_t next;
        DWORD protect;
        if (!VirtualQuery((void *)addr, &info, sizeof(info))) {
            return 0;
        }
        protect = info.Protect & 0xFF;
        if (info.State != MEM_COMMIT || info.Type != MEM_PRIVATE || (info.Protect & PAGE_GUARD) ||
            (protect != PAGE_READWRITE && protect != PAGE_WRITECOPY && protect != PAGE_EXECUTE_READWRITE &&
             protect != PAGE_EXECUTE_WRITECOPY)) {
            return 0;
        }
        if (info.RegionSize == 0 || info.RegionSize > ~(uintptr_t)0 - (uintptr_t)info.BaseAddress) {
            return 0;
        }
        next = (uintptr_t)info.BaseAddress + info.RegionSize;
        if (next <= addr) {
            return 0;
        }
        addr = next;
    }
    return 1;
}

static int mem_write(void *ctx, uintptr_t addr, const void *src, size_t size) {
    DWORD old_protect;
    (void)ctx;
    if (!region_private_writable(addr, size)) {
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
    fflush(file);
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

static void game_image_range(void) {
    IMAGE_DOS_HEADER *dos;
    IMAGE_NT_HEADERS *nt;
    if (g_game_end > g_game_base) {
        return;
    }
    g_game_base = (uintptr_t)GetModuleHandleA(NULL);
    dos = (IMAGE_DOS_HEADER *)g_game_base;
    if (!g_game_base || dos->e_magic != IMAGE_DOS_SIGNATURE) {
        g_game_base = 0;
        g_game_end = 0;
        return;
    }
    nt = (IMAGE_NT_HEADERS *)(g_game_base + (uintptr_t)dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        g_game_base = 0;
        g_game_end = 0;
        return;
    }
    g_game_end = g_game_base + nt->OptionalHeader.SizeOfImage;
}

static int pointer_in_game_image(uintptr_t addr) {
    game_image_range();
    return g_game_end > g_game_base && addr >= g_game_base && addr < g_game_end;
}

static int executable_protect(DWORD protect) {
    protect &= 0xFF;
    return protect == PAGE_EXECUTE || protect == PAGE_EXECUTE_READ || protect == PAGE_EXECUTE_READWRITE ||
           protect == PAGE_EXECUTE_WRITECOPY;
}

static int range_readable(uintptr_t addr, size_t size) {
    MEMORY_BASIC_INFORMATION info;
    uintptr_t end = addr + size;
    if (!addr || end < addr) {
        return 0;
    }
    while (addr < end) {
        uintptr_t base;
        uintptr_t next;
        if (!VirtualQuery((void *)addr, &info, sizeof(info)) || info.State != MEM_COMMIT ||
            (info.Protect & PAGE_GUARD) || !readable_protect(info.Protect)) {
            return 0;
        }
        base = (uintptr_t)info.BaseAddress;
        if (info.RegionSize > ~(uintptr_t)0 - base) {
            return 0;
        }
        next = base + info.RegionSize;
        if (next <= addr) {
            return 0;
        }
        addr = next;
    }
    return 1;
}

typedef struct CodeHits {
    int count;
    uintptr_t first;
    uint32_t operand;
    int operands_agree;
    int (*accept)(uintptr_t hit, void *ctx);
    void *ctx;
} CodeHits;

/* Counts matches across every executable section of the game image and
 * records whether the 32-bit operand at operand_at is the same in all of them. */
static void find_in_code(const char *pattern, int operand_at, CodeHits *hits) {
    IMAGE_DOS_HEADER *dos;
    IMAGE_NT_HEADERS *nt;
    IMAGE_SECTION_HEADER *section;
    int (*accept)(uintptr_t hit, void *ctx) = hits->accept;
    void *ctx = hits->ctx;
    int i;
    memset(hits, 0, sizeof(*hits));
    hits->operands_agree = 1;
    game_image_range();
    if (g_game_end <= g_game_base) {
        return;
    }
    dos = (IMAGE_DOS_HEADER *)g_game_base;
    nt = (IMAGE_NT_HEADERS *)(g_game_base + (uintptr_t)dos->e_lfanew);
    section = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++, section++) {
        const uint8_t *data;
        size_t size = section->Misc.VirtualSize;
        size_t at = 0;
        if (!(section->Characteristics & IMAGE_SCN_MEM_EXECUTE) || size == 0) {
            continue;
        }
        data = (const uint8_t *)(g_game_base + section->VirtualAddress);
        if (!range_readable((uintptr_t)data, size)) {
            continue;
        }
        for (;;) {
            long found = code_find(data, size, pattern, at);
            uint32_t operand = 0;
            if (found < 0) {
                break;
            }
            at = (size_t)found + 1;
            if (accept && !accept((uintptr_t)(data + found), ctx)) {
                continue;
            }
            if (operand_at >= 0) {
                memcpy(&operand, data + found + operand_at, sizeof(operand));
            }
            if (hits->count == 0) {
                hits->first = (uintptr_t)(data + found);
                hits->operand = operand;
            } else if (operand != hits->operand) {
                hits->operands_agree = 0;
            }
            hits->count++;
        }
    }
}

int gamehook_find_code(const char *pattern, int (*accept)(uintptr_t hit, void *ctx), void *ctx, uintptr_t *first) {
    CodeHits found;
    found.accept = accept;
    found.ctx = ctx;
    find_in_code(pattern, -1, &found);
    if (first) {
        *first = found.first;
    }
    return found.count;
}

static void find_code_sites(void) {
    CodeHits hits = {0};
    char line[160];
    g_code_scanned = 1;
#ifndef PADBIND_LITE
    optionmenu_install(log_line);
#endif
    find_in_code(SIG_PAD_GET_SETTING, -1, &hits);
    if (hits.count != 1) {
        snprintf(line, sizeof(line), "pad setting accessor not found (matches=%d), using the memory scan", hits.count);
        log_line(line);
        return;
    }
    find_in_code(SIG_PAD_EXT, SIG_PAD_EXT_GLOBAL, &hits);
    if (hits.count == 0 || !hits.operands_agree || !pointer_in_game_image(hits.operand)) {
        snprintf(line, sizeof(line), "pad singleton not found (matches=%d), using the memory scan", hits.count);
        log_line(line);
        return;
    }
    g_pad_ext_global = hits.operand;
    snprintf(line, sizeof(line), "pad singleton pointer at=%08lX", (unsigned long)g_pad_ext_global);
    log_line(line);
}

static int object_looks_like_key(uintptr_t object, const KeyLayout *layout) {
    uint32_t vtable = 0;
    uint32_t method = 0;
    MEMORY_BASIC_INFORMATION info;
    if ((object & 3u) || !region_private_writable(object, (size_t)layout->object_size)) {
        return 0;
    }
    if (!safe_copy(object, &vtable, sizeof(vtable)) || !pointer_in_game_image(vtable)) {
        return 0;
    }
    if (!safe_copy(vtable, &method, sizeof(method)) || !method) {
        return 0;
    }
    if (!VirtualQuery((void *)(uintptr_t)method, &info, sizeof(info)) || info.State != MEM_COMMIT ||
        (info.Protect & PAGE_GUARD) || !executable_protect(info.Protect)) {
        return 0;
    }
    return 1;
}

static int table_objects_are_private(uintptr_t pointers, const KeyLayout *layout) {
    int index;
    int other;
    uint32_t objects[KEY_TABLE_LEN];
    if (!region_private_writable(pointers, (size_t)KEY_TABLE_BASE_LEN * 4u)) {
        return 0;
    }
    for (index = 0; index < KEY_TABLE_BASE_LEN; index++) {
        if (!safe_copy(pointers + (uintptr_t)index * 4u, &objects[index], sizeof(objects[index])) ||
            objects[index] == 0) {
            return 0;
        }
        if (!object_looks_like_key(objects[index], layout)) {
            return 0;
        }
        for (other = 0; other < index; other++) {
            if (objects[other] == objects[index]) {
                return 0;
            }
        }
    }
    return 1;
}

static int table_objects_unchanged(const FoundTable *table) {
    int index;
    for (index = 0; index < KEY_TABLE_LEN; index++) {
        uint32_t object = 0;
        if (index >= KEY_TABLE_BASE_LEN) {
            if (table->objects[index] &&
                (!key_table_entry(&g_mem, table->pointers, &table->layout, index, &object) ||
                 object != table->objects[index])) {
                return 0;
            }
            continue;
        }
        if (!safe_copy(table->pointers + (uintptr_t)index * 4u, &object, sizeof(object)) ||
            object != table->objects[index]) {
            return 0;
        }
    }
    return 1;
}

static void snapshot_table(FoundTable *table) {
    int kb;
    table->changed_tick = 0;
    memset(table->wrote, 0, sizeof(table->wrote));
    for (kb = 0; kb < KEY_TABLE_LEN; kb++) {
        uint32_t object = 0;
        table->objects[kb] = 0;
        memset(&table->original[kb], 0, sizeof(table->original[kb]));
        if (key_table_entry(&g_mem, table->pointers, &table->layout, kb, &object)) {
            table->objects[kb] = object;
            key_read_entry(&g_mem, object, &table->layout, &table->original[kb]);
        }
    }
}

static uintptr_t scan_limit(void) {
    SYSTEM_INFO sys;
    uintptr_t limit;
    GetSystemInfo(&sys);
    limit = (uintptr_t)sys.lpMaximumApplicationAddress;
    if (limit < 0x10000u) {
        limit = 0x7FFEFFFFu;
    }
    if (limit > g_scan_top) {
        g_scan_top = limit;
    }
    return limit;
}

static int region_span(const MEMORY_BASIC_INFORMATION *info, uintptr_t *base, uintptr_t *end) {
    *base = (uintptr_t)info->BaseAddress;
    if (info->RegionSize > ~(uintptr_t)0 - *base) {
        return 0;
    }
    *end = *base + info->RegionSize;
    return *end > *base;
}

static int layout_heads_match(uintptr_t pointers, const KeyLayout *layout) {
    uint32_t first = 0;
    uint32_t second = 0;
    uint8_t kbc1 = 0;
    uint8_t kbc2 = 0;
    if (!mem_read(NULL, pointers + 4u, &first, sizeof(first)) || first < 0x10000u) {
        return 0;
    }
    if (!mem_read(NULL, pointers + 8u, &second, sizeof(second)) || second < 0x10000u) {
        return 0;
    }
    if (!mem_read(NULL, (uintptr_t)first + (uintptr_t)layout->kbc_off, &kbc1, sizeof(kbc1)) || kbc1 != 1) {
        return 0;
    }
    if (!mem_read(NULL, (uintptr_t)second + (uintptr_t)layout->kbc_off, &kbc2, sizeof(kbc2)) || kbc2 != 2) {
        return 0;
    }
    return 1;
}

static void consider_pointers(uintptr_t pointers) {
    int count = 0;
    const KeyLayout *layouts = key_layout_candidates(&count);
    int i;
    if (g_table_count >= MAX_TABLES || already_have_table(pointers)) {
        return;
    }
    for (i = 0; i < count; i++) {
        int matches;
        if (!layout_heads_match(pointers, &layouts[i])) {
            continue;
        }
        matches = key_table_index_matches(&g_mem, pointers, &layouts[i]);
        if (matches > g_scan_best_matches) {
            g_scan_best_matches = matches;
        }
        if (!key_table_valid(&g_mem, pointers, &layouts[i])) {
            continue;
        }
        if (!table_objects_are_private(pointers, &layouts[i])) {
            if (g_logged_reject < 4) {
                char line[96];
                snprintf(line, sizeof(line), "action table candidate rejected at=%08lX", (unsigned long)pointers);
                log_line(line);
                g_logged_reject++;
            }
            continue;
        }
        g_tables[g_table_count].pointers = pointers;
        g_tables[g_table_count].layout = layouts[i];
        snapshot_table(&g_tables[g_table_count]);
        {
            char line[160];
            int kb;
            int extra = 0;
            for (kb = KEY_TABLE_BASE_LEN; kb < KEY_TABLE_LEN; kb++) {
                extra += g_tables[g_table_count].objects[kb] != 0;
            }
            snprintf(line, sizeof(line), "action table %d at=%08lX first=%08lX layout=%d slots=%d", g_table_count,
                     (unsigned long)pointers, (unsigned long)g_tables[g_table_count].objects[0], i,
                     KEY_TABLE_BASE_LEN + extra);
            log_line(line);
        }
        g_table_count++;
        return;
    }
}

static int key_run_candidate(uintptr_t pointers) {
    int count = 0;
    const KeyLayout *layouts = key_layout_candidates(&count);
    uint32_t heads[3];
    int i;
    if (!safe_copy(pointers, heads, sizeof(heads))) {
        return 0;
    }
    if (heads[1] < 0x10000u || heads[2] < 0x10000u) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        uint8_t kbc1 = 0;
        uint8_t kbc2 = 0;
        if (!safe_copy((uintptr_t)heads[1] + (uintptr_t)layouts[i].kbc_off, &kbc1, sizeof(kbc1))) {
            continue;
        }
        if (!safe_copy((uintptr_t)heads[2] + (uintptr_t)layouts[i].kbc_off, &kbc2, sizeof(kbc2))) {
            continue;
        }
        if (kbc1 == 1 && kbc2 == 2) {
            return 1;
        }
    }
    return 0;
}

#define SCAN_BUDGET_MS 40
#define SCAN_CHUNK 65536

static int scan_budget_gone(DWORD started) {
    return GetTickCount() - started >= SCAN_BUDGET_MS;
}

static uintptr_t scan_header_bytes(uintptr_t cursor, uintptr_t end, DWORD started) {
    static const int k_pointer_delta[] = {12, 16, 8, 4, 20};
    unsigned char buf[SCAN_CHUNK + 24];
    while (range_fits(cursor, end, 4) && g_table_count < MAX_TABLES) {
        size_t want = (size_t)(end - cursor);
        size_t extra;
        size_t offset;
        if (scan_budget_gone(started)) {
            return cursor;
        }
        if (want > SCAN_CHUNK) {
            want = SCAN_CHUNK;
        }
        extra = 20;
        if (want + extra > (size_t)(end - cursor)) {
            extra = (size_t)(end - cursor) - want;
        }
        if (!safe_copy(cursor, buf, want + extra)) {
            uintptr_t next = (cursor + 0x1000u) & ~(uintptr_t)0xFFFu;
            if (next <= cursor) {
                return end;
            }
            cursor = next;
            continue;
        }
        for (offset = 0; offset + 4 <= want; offset += 4) {
            uint32_t length = 0;
            int delta;
            memcpy(&length, buf + offset, sizeof(length));
            if (length != KEY_TABLE_LEN) {
                continue;
            }
            g_scan_length_hits++;
            for (delta = 0; delta < (int)(sizeof(k_pointer_delta) / sizeof(k_pointer_delta[0])); delta++) {
                uint32_t pointers = 0;
                size_t field = offset + (size_t)k_pointer_delta[delta];
                if (field + 4 <= want + extra) {
                    memcpy(&pointers, buf + field, sizeof(pointers));
                } else if (!safe_copy(cursor + field, &pointers, sizeof(pointers))) {
                    continue;
                }
                if (pointers < 0x10000u || (pointers & 3u)) {
                    continue;
                }
                consider_pointers(pointers);
                if (g_table_count >= MAX_TABLES) {
                    return end;
                }
            }
        }
        cursor += want;
    }
    return cursor;
}

static uintptr_t scan_pointer_bytes(uintptr_t cursor, uintptr_t end, DWORD started) {
    unsigned char buf[SCAN_CHUNK];
    while (range_fits(cursor, end, 4) && g_table_count < MAX_TABLES) {
        size_t want = (size_t)(end - cursor);
        size_t offset;
        if (scan_budget_gone(started)) {
            return cursor;
        }
        if (want > SCAN_CHUNK) {
            want = SCAN_CHUNK;
        }
        want &= ~(size_t)3u;
        if (want < 4 || !safe_copy(cursor, buf, want)) {
            uintptr_t next = (cursor + 0x1000u) & ~(uintptr_t)0xFFFu;
            if (next <= cursor) {
                return end;
            }
            cursor = next;
            continue;
        }
        for (offset = 0; offset + 4 <= want; offset += 4) {
            uint32_t pointers = 0;
            memcpy(&pointers, buf + offset, sizeof(pointers));
            if (pointers < 0x10000u || (pointers & 3u)) {
                continue;
            }
            if (!key_run_candidate(cursor + offset)) {
                continue;
            }
            consider_pointers(cursor + offset);
            if (g_table_count >= MAX_TABLES) {
                return end;
            }
        }
        cursor += want;
    }
    return cursor;
}

static void finish_scan_pass(void) {
    char line[220];
    int finished_phase = g_scan_phase;
    if (g_scan_phase == 0) {
        g_header_passes++;
        if (g_masks_ready) {
            /* Rebuilt tables may only be reachable through pointer arrays,
             * so a rescan always runs both passes. */
            g_scan_phase = 1;
        } else if (g_table_count == 0 && g_header_passes >= 3 && g_scan_length_hits > 0) {
            g_scan_phase = 1;
            log_line("header scan found no action table, checking pointer arrays");
        }
    } else {
        g_scan_phase = 0;
    }
    g_scan_addr = 0x10000;
    if (g_masks_ready && finished_phase == 1) {
        if (g_table_count == g_tables_at_pass) {
            g_scan_done = 1;
            if (g_rescanning) {
                snprintf(line, sizeof(line), "rescan finished with %d action tables", g_table_count);
                log_line(line);
                g_rescanning = 0;
            }
        }
        g_tables_at_pass = g_table_count;
    }
    if (g_table_count == 0) {
        if (!g_logged_scan || g_scan_length_hits != g_logged_hits || g_scan_best_matches != g_logged_matches) {
            snprintf(line, sizeof(line),
                     "scan lengthHits=%d bestIndexMatches=%d tables=%d top=%08lX",
                     g_scan_length_hits, g_scan_best_matches, g_table_count, (unsigned long)g_scan_top);
            log_line(line);
            g_logged_scan = 1;
            g_logged_hits = g_scan_length_hits;
            g_logged_matches = g_scan_best_matches;
        }
        if (!g_logged_wait) {
            log_line("waiting for the game action tables");
            g_logged_wait = 1;
        }
        g_scan_length_hits = 0;
        g_scan_best_matches = 0;
    }
}

static void scan_key_tables(void) {
    uintptr_t limit = scan_limit();
    DWORD started = GetTickCount();
    if (!g_scan_addr) {
        g_scan_addr = 0x10000;
    }
    if (!g_logged_scanning) {
        log_line("scanning for the game action tables");
        g_logged_scanning = 1;
        g_scan_progress_tick = started;
    }
    while (!g_scan_done && g_table_count < MAX_TABLES && GetTickCount() - started < SCAN_BUDGET_MS) {
        MEMORY_BASIC_INFORMATION info;
        uintptr_t base;
        uintptr_t end;
        uintptr_t cursor;
        if (g_scan_addr >= limit || !VirtualQuery((void *)g_scan_addr, &info, sizeof(info))) {
            finish_scan_pass();
            return;
        }
        if (!region_span(&info, &base, &end)) {
            finish_scan_pass();
            return;
        }
        cursor = g_scan_addr > base ? g_scan_addr : base;
        if (info.State == MEM_COMMIT && !(info.Protect & PAGE_GUARD) && readable_protect(info.Protect) &&
            info.RegionSize >= 16) {
            cursor = (cursor + 3u) & ~(uintptr_t)3u;
            if (g_scan_phase == 0) {
                cursor = scan_header_bytes(cursor, end, started);
            } else if (info.Type == MEM_PRIVATE) {
                cursor = scan_pointer_bytes(cursor, end, started);
            } else {
                cursor = end;
            }
        } else {
            cursor = end;
        }
        if (cursor < end) {
            g_scan_addr = cursor;
            return;
        }
        if (end <= g_scan_addr) {
            finish_scan_pass();
            return;
        }
        g_scan_addr = end;
    }
    if (g_table_count == 0 && GetTickCount() - g_scan_progress_tick >= 2000) {
        char line[220];
        snprintf(line, sizeof(line), "scanning at=%08lX hits=%d tables=%d phase=%d",
                 (unsigned long)g_scan_addr, g_scan_length_hits, g_table_count, g_scan_phase);
        log_line(line);
        g_scan_progress_tick = GetTickCount();
    }
}

static void publish_snapshot(void) {
    if (!g_lock_ready) {
        return;
    }
    {
        ChordTable chords;
        PadBind defaults[PAD_ACT_COUNT];
        uint8_t default_ready[PAD_ACT_COUNT];
        int action;
        memset(defaults, 0, sizeof(defaults));
        memset(default_ready, 0, sizeof(default_ready));
        if (g_masks_ready && g_table_count > 0) {
            chord_table_build(&chords, &g_cfg, &g_masks, g_tables[0].original);
            for (action = 0; action < PAD_ACT_COUNT; action++) {
                int kb = pad_action_kb(action);
                if (kb >= 0 && kb < KEY_TABLE_LEN) {
                    default_ready[action] =
                        (uint8_t)key_snap_bind(&g_tables[0].original[kb], &g_masks, &defaults[action]);
                }
                if (!default_ready[action] && g_pad_count > 0) {
                    int slot = pad_action_pad_slot_at(action, 0);
                    if (slot >= 0 && slot < PAD_SETTING_COUNT) {
                        memset(&defaults[action], 0, sizeof(defaults[action]));
                        defaults[action].chord[0].buttons = pad_mask_buttons(g_pads[0].original[slot], &g_masks);
                        default_ready[action] = defaults[action].chord[0].buttons != 0;
                    }
                }
            }
        } else {
            memset(&chords, 0, sizeof(chords));
        }
        EnterCriticalSection(&g_pub_lock);
        memcpy(g_pub_defaults, defaults, sizeof(defaults));
        memcpy(g_pub_default_ready, default_ready, sizeof(default_ready));
        g_pub_cfg = g_cfg;
        g_pub_masks = g_masks;
        g_pub_touch = g_touch_original;
        g_pub_chords = chords;
        g_pub_ready = g_masks_ready && g_touch_original_ready;
        LeaveCriticalSection(&g_pub_lock);
    }
}

static void finish_pad_pass(void) {
    g_pad_passes++;
    if (g_pad_count > 0 && g_pad_count == g_pads_at_pass) {
        g_pad_done = 1;
    } else if (g_pad_passes >= 2) {
        /* A miss must not restart a full memory walk every tick. */
        g_pad_done = 1;
    }
    g_pads_at_pass = g_pad_count;
    g_pad_addr = 0x10000;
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

static int find_pad_direct(void) {
    uint32_t pad_ext = 0;
    uintptr_t setting_addr;
    uint32_t setting[PAD_SETTING_COUNT];
    char line[128];
    if (!g_pad_ext_global || !safe_copy(g_pad_ext_global, &pad_ext, sizeof(pad_ext)) || pad_ext < 0x10000u) {
        return 0;
    }
    setting_addr = (uintptr_t)pad_ext + PAD_INFO_OFFSET + PAD_SETTING_OFFSET;
    if (!safe_copy(setting_addr, setting, sizeof(setting)) || !pad_setting_matches(setting, &g_masks) ||
        !region_private_writable(setting_addr, sizeof(setting))) {
        if (!g_logged_pad_direct) {
            snprintf(line, sizeof(line), "pad setting table at=%08lX did not match, using the memory scan",
                     (unsigned long)setting_addr);
            log_line(line);
            g_logged_pad_direct = 1;
        }
        return 0;
    }
    if (!already_have_pad(setting_addr)) {
        g_pads[g_pad_count].setting = setting_addr;
        memcpy(g_pads[g_pad_count].original, setting, sizeof(setting));
        memset(g_pads[g_pad_count].wrote, 0, sizeof(g_pads[g_pad_count].wrote));
        g_pad_count++;
        snprintf(line, sizeof(line), "pad setting table at=%08lX read from the pad singleton",
                 (unsigned long)setting_addr);
        log_line(line);
    }
    g_pad_done = 1;
    return 1;
}

static void scan_pad_tables(void) {
    uintptr_t limit = scan_limit();
    DWORD started = GetTickCount();
    size_t bytes = PAD_SETTING_COUNT * sizeof(uint32_t);
    if (!g_masks_ready || g_pad_done || g_pad_count >= MAX_PAD_TABLES) {
        return;
    }
    if (find_pad_direct()) {
        return;
    }
    if (!g_pad_addr) {
        g_pad_addr = 0x10000;
    }
    if (!g_logged_pad_scan) {
        log_line("scanning pad setting tables");
        g_logged_pad_scan = 1;
    }
    while (!g_pad_done && g_pad_count < MAX_PAD_TABLES && GetTickCount() - started < SCAN_BUDGET_MS) {
        MEMORY_BASIC_INFORMATION info;
        uintptr_t base;
        uintptr_t end;
        uintptr_t cursor;
        if (g_pad_addr >= limit || !VirtualQuery((void *)g_pad_addr, &info, sizeof(info))) {
            finish_pad_pass();
            return;
        }
        if (!region_span(&info, &base, &end)) {
            finish_pad_pass();
            return;
        }
        cursor = g_pad_addr > base ? g_pad_addr : base;
        if (info.State == MEM_COMMIT && info.Type == MEM_PRIVATE && !(info.Protect & PAGE_GUARD) &&
            readable_protect(info.Protect) && info.RegionSize >= bytes) {
            cursor = (cursor + 3u) & ~(uintptr_t)3u;
            while (range_fits(cursor, end, bytes) && g_pad_count < MAX_PAD_TABLES) {
                static unsigned char buf[SCAN_CHUNK + PAD_SETTING_COUNT * sizeof(uint32_t)];
                size_t want = (size_t)(end - cursor);
                size_t offset;
                if (scan_budget_gone(started)) {
                    g_pad_addr = cursor;
                    return;
                }
                if (want > sizeof(buf)) {
                    want = sizeof(buf);
                }
                if (!safe_copy(cursor, buf, want)) {
                    break;
                }
                for (offset = 0; offset + bytes <= want && g_pad_count < MAX_PAD_TABLES; offset += 4) {
                    uint32_t setting[PAD_SETTING_COUNT];
                    uint32_t jump;
                    memcpy(&jump, buf + offset + 0x1Bu * sizeof(uint32_t), sizeof(jump));
                    if (jump != g_masks.button[BTN_A]) {
                        continue;
                    }
                    memcpy(setting, buf + offset, bytes);
                    if (pad_setting_matches(setting, &g_masks) && !already_have_pad(cursor + offset) &&
                        region_private_writable(cursor + offset, bytes)) {
                        g_pads[g_pad_count].setting = cursor + offset;
                        memcpy(g_pads[g_pad_count].original, setting, sizeof(setting));
                        g_pad_count++;
                    }
                }
                cursor += want - bytes + 4;
            }
        }
        if (end <= g_pad_addr) {
            finish_pad_pass();
            return;
        }
        g_pad_addr = end;
    }
}

static int snap_equal(const KeyEntrySnap *left, const KeyEntrySnap *right) {
    return left->flag == right->flag && left->pad == right->pad && left->pad2 == right->pad2;
}

static void refresh_table_defaults(FoundTable *table, const PadConfig *cfg) {
    int action;
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        int which;
        for (which = 0; which < pad_action_kb_count(action); which++) {
            int kb = pad_action_kb_at(action, which);
            uint32_t object = 0;
            KeyEntrySnap live;
            if (kb < 0 || kb >= KEY_TABLE_LEN) {
                continue;
            }
            if (key_effective_bind(cfg, action, &g_masks, &table->original[kb], NULL) ||
                key_entry_mirrors_primary(action, which, table->original)) {
                continue;
            }
            if (!key_table_entry(&g_mem, table->pointers, &table->layout, kb, &object)) {
                continue;
            }
            if (!key_read_entry(&g_mem, object, &table->layout, &live)) {
                continue;
            }
            if (!table->wrote[kb]) {
                if (!snap_equal(&live, &table->original[kb])) {
                    table->original[kb] = live;
                }
                continue;
            }
            if (!snap_equal(&live, &table->written[kb]) && !snap_equal(&live, &table->original[kb])) {
                table->original[kb] = live;
                table->wrote[kb] = 0;
            }
        }
    }
}

static void log_follow_ups(void) {
    char line[160];
    const KeyEntrySnap *original;
    if (g_table_count <= 0) {
        return;
    }
    original = g_tables[0].original;
    if (key_follow_up_primary(0x1A, original) >= 0) {
        snprintf(line, sizeof(line),
                 "Linking Throw: its controller follow-up slot ships on the same buttons and follows the binding (%08lX)",
                 (unsigned long)original[0x1A].pad);
    } else {
        snprintf(line, sizeof(line),
                 "Linking Throw: its controller follow-up slot ships on its own buttons and keeps them (%08lX, Linking "
                 "Throw %08lX)",
                 (unsigned long)original[0x1A].pad, (unsigned long)original[0x19].pad);
    }
    log_line(line);
}

static void remember_follow_up_writes(FoundTable *table) {
    int i;
    for (i = 0; i < key_follow_up_count(); i++) {
        int kb = key_follow_up_at(i);
        int primary = key_follow_up_primary(kb, table->original);
        uint32_t object = 0;
        table->wrote[kb] = 0;
        if (primary < 0 || !table->wrote[primary] || !key_table_entry(&g_mem, table->pointers, &table->layout, kb, &object)) {
            continue;
        }
        if (key_read_entry(&g_mem, object, &table->layout, &table->written[kb])) {
            table->wrote[kb] = 1;
        }
    }
}

static void remember_table_writes(FoundTable *table, const PadConfig *cfg) {
    int action;
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        int which;
        for (which = 0; which < pad_action_kb_count(action); which++) {
            int kb = pad_action_kb_at(action, which);
            uint32_t object = 0;
            if (kb < 0 || kb >= KEY_TABLE_LEN) {
                continue;
            }
            if (!key_effective_bind(cfg, action, &g_masks, &table->original[kb], NULL) &&
                !key_entry_mirrors_primary(action, which, table->original)) {
                table->wrote[kb] = 0;
                continue;
            }
            if (!key_table_entry(&g_mem, table->pointers, &table->layout, kb, &object)) {
                continue;
            }
            if (key_read_entry(&g_mem, object, &table->layout, &table->written[kb])) {
                table->wrote[kb] = 1;
            }
        }
    }
    remember_follow_up_writes(table);
}

static void refresh_pad_defaults(FoundPad *pad, const uint32_t *setting, const PadConfig *cfg) {
    int action;
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        int which;
        if (!pad_chord_is_keep(cfg->bind[action].chord[0])) {
            continue;
        }
        for (which = 0; which < pad_action_pad_slot_count(action); which++) {
            int slot = pad_action_pad_slot_at(action, which);
            if (slot < 0 || slot >= PAD_SETTING_COUNT) {
                continue;
            }
            if (!pad->wrote[slot]) {
                if (setting[slot] != pad->original[slot]) {
                    pad->original[slot] = setting[slot];
                }
                continue;
            }
            if (setting[slot] != pad->written[slot] && setting[slot] != pad->original[slot]) {
                pad->original[slot] = setting[slot];
                pad->wrote[slot] = 0;
            }
        }
    }
}

static void remember_pad_writes(FoundPad *pad, const uint32_t *setting, const PadConfig *cfg) {
    int action;
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        int which;
        for (which = 0; which < pad_action_pad_slot_count(action); which++) {
            int slot = pad_action_pad_slot_at(action, which);
            if (slot < 0 || slot >= PAD_SETTING_COUNT) {
                continue;
            }
            if (pad_chord_is_keep(cfg->bind[action].chord[0])) {
                pad->wrote[slot] = 0;
                continue;
            }
            pad->written[slot] = setting[slot];
            pad->wrote[slot] = 1;
        }
    }
}

/* The game rebuilds its key entries on login and job change. Entries that
 * still hold this addon's writes keep the original read before the rebuild. */
static void reload_table(FoundTable *table, int index) {
    static KeyEntrySnap old_original[KEY_TABLE_LEN];
    static KeyEntrySnap old_written[KEY_TABLE_LEN];
    uint8_t old_wrote[KEY_TABLE_LEN];
    char line[96];
    int kb;
    memcpy(old_original, table->original, sizeof(old_original));
    memcpy(old_written, table->written, sizeof(old_written));
    memcpy(old_wrote, table->wrote, sizeof(old_wrote));
    snapshot_table(table);
    for (kb = 0; kb < KEY_TABLE_LEN; kb++) {
        if (old_wrote[kb] && snap_equal(&table->original[kb], &old_written[kb])) {
            table->original[kb] = old_original[kb];
        }
    }
    if (index == 0) {
        g_touch_original = table->original[0x02];
    }
    snprintf(line, sizeof(line), "action table %d reloaded by the game, applying bindings again", index);
    log_line(line);
}

static void drop_table(int index) {
    char line[96];
    snprintf(line, sizeof(line), g_input_root ? "action table %d went away" : "action table %d went away, scanning again",
             index);
    log_line(line);
    if (index < g_table_count - 1) {
        memmove(&g_tables[index], &g_tables[index + 1], (size_t)(g_table_count - 1 - index) * sizeof(g_tables[0]));
    }
    g_table_count--;
    g_tables_at_pass = g_table_count;
    g_scan_done = 0;
    g_rescanning = 1;
}

static void apply_all(const PadConfig *cfg) {
    int i;
    for (i = 0; i < g_table_count; i++) {
        if (!key_table_valid(&g_mem, g_tables[i].pointers, &g_tables[i].layout) ||
            !table_objects_are_private(g_tables[i].pointers, &g_tables[i].layout)) {
            drop_table(i);
            i--;
            continue;
        }
        if (!table_objects_unchanged(&g_tables[i])) {
            /* Wait for the rebuild to settle before reading its new defaults. */
            if (!g_tables[i].changed_tick) {
                g_tables[i].changed_tick = GetTickCount() | 1u;
                continue;
            }
            if (GetTickCount() - g_tables[i].changed_tick < TABLE_SETTLE_MS) {
                continue;
            }
            reload_table(&g_tables[i], i);
        } else {
            g_tables[i].changed_tick = 0;
        }
        refresh_table_defaults(&g_tables[i], cfg);
        key_apply_table(&g_mem, g_tables[i].pointers, &g_tables[i].layout, &g_masks, cfg, g_tables[i].original);
        remember_table_writes(&g_tables[i], cfg);
    }
    for (i = 0; i < g_pad_count; i++) {
        uint32_t setting[PAD_SETTING_COUNT];
        if (!safe_copy(g_pads[i].setting, setting, sizeof(setting))) {
            continue;
        }
        if (!cfg->enabled) {
            mem_write(NULL, g_pads[i].setting, g_pads[i].original, sizeof(g_pads[i].original));
            continue;
        }
        refresh_pad_defaults(&g_pads[i], setting, cfg);
        pad_setting_apply(setting, &g_masks, cfg, g_pads[i].original);
        remember_pad_writes(&g_pads[i], setting, cfg);
        mem_write(NULL, g_pads[i].setting, setting, sizeof(setting));
    }
}

void gamehook_follow_input_manager(uint32_t root) {
    g_input_root = root;
}

static int listed(const uint32_t *arrays, int count, uintptr_t pointers) {
    int i;
    for (i = 0; i < count; i++) {
        if (arrays[i] == pointers) {
            return 1;
        }
    }
    return 0;
}

/* The input manager replaces a key set's array when the client reloads its
 * key config, so the tables are reread from it every tick. */
static void follow_key_sets(void) {
    uint32_t arrays[INPUT_KEY_SETS];
    uint32_t manager = 0;
    int count = 0;
    int set;
    int i;
    if (!safe_copy(g_input_root, &manager, sizeof(manager)) || !manager) {
        return;
    }
    for (set = 0; set < INPUT_KEY_SETS; set++) {
        uint32_t array = 0;
        if (safe_copy(manager + INPUT_KEY_SET_ARRAY + (uint32_t)set * INPUT_KEY_SET_STRIDE, &array, sizeof(array)) &&
            array) {
            arrays[count++] = array;
        }
    }
    for (i = 0; i < g_table_count; i++) {
        if (!listed(arrays, count, g_tables[i].pointers)) {
            drop_table(i);
            i--;
        }
    }
    for (i = 0; i < count; i++) {
        consider_pointers(arrays[i]);
    }
}

static void discover(void) {
    char line[220];
    int i;
    if (g_input_root) {
        follow_key_sets();
    } else if (!g_scan_done) {
        scan_key_tables();
    }
    if (g_table_count > 0 && !g_masks_ready) {
        for (i = 0; i < g_table_count; i++) {
            if (!key_learn_masks(&g_mem, g_tables[i].pointers, &g_tables[i].layout, &g_masks)) {
                continue;
            }
            g_masks_ready = 1;
            g_touch_original = g_tables[i].original[0x02];
            g_touch_original_ready = 1;
            g_tables_at_pass = g_table_count;
            publish_snapshot();
            snprintf(line, sizeof(line),
                     "learned masks A=%08lX B=%08lX X=%08lX Y=%08lX LB=%08lX LT=%08lX Back=%08lX Start=%08lX "
                     "LB flag=%04X tables=%d",
                     (unsigned long)g_masks.button[BTN_A], (unsigned long)g_masks.button[BTN_B],
                     (unsigned long)g_masks.button[BTN_X], (unsigned long)g_masks.button[BTN_Y],
                     (unsigned long)g_masks.button[BTN_LB], (unsigned long)g_masks.button[BTN_LT],
                     (unsigned long)g_masks.button[BTN_BACK], (unsigned long)g_masks.button[BTN_START],
                     g_masks.modifier_flag[BTN_LB], g_table_count);
            log_line(line);
            break;
        }
        if (!g_masks_ready && !g_logged_learn) {
            snprintf(line, sizeof(line), "found %d action tables but could not learn button masks", g_table_count);
            log_line(line);
            g_logged_learn = 1;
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
    if (!g_code_scanned) {
        find_code_sites();
    }
    discover();
    if (g_masks_ready) {
        char line[220];
        apply_all(&cfg);
        if (!g_logged_ready) {
            log_line("action bindings applied");
            log_follow_ups();
            g_logged_ready = 1;
        }
        if (!g_pad_done) {
            scan_pad_tables();
        }
        if (g_pad_done && !g_logged_pads) {
            snprintf(line, sizeof(line), "found %d pad setting tables", g_pad_count);
            log_line(line);
            g_logged_pads = 1;
        }
        apply_all(&cfg);
        publish_snapshot();
        if (!g_logged_interact && g_table_count > 0) {
            uint32_t object = 0;
            KeyEntrySnap live;
            if (safe_copy(g_tables[0].pointers + 0x02u * 4u, &object, sizeof(object)) && object &&
                key_read_entry(&g_mem, object, &g_tables[0].layout, &live)) {
                snprintf(line, sizeof(line), "interact live mask=%08lX flag=%04X tables=%d",
                         (unsigned long)live.pad, live.flag, g_table_count);
                log_line(line);
                g_logged_interact = 1;
            }
        }
    } else {
        char line[220];
        if (!g_input_root && g_scan_lines < 8 &&
            (!g_logged_scan || g_scan_length_hits != g_logged_hits || g_scan_best_matches != g_logged_matches ||
             g_table_count != g_logged_tables)) {
            snprintf(line, sizeof(line),
                     "scan lengthHits=%d bestIndexMatches=%d tables=%d top=%08lX",
                     g_scan_length_hits, g_scan_best_matches, g_table_count, (unsigned long)g_scan_top);
            log_line(line);
            g_logged_scan = 1;
            g_logged_hits = g_scan_length_hits;
            g_logged_matches = g_scan_best_matches;
            g_logged_tables = g_table_count;
            g_scan_lines++;
        }
        if (!g_logged_wait) {
            log_line("waiting for the game action tables");
            g_logged_wait = 1;
        }
    }
    LeaveCriticalSection(&g_lock);
    if (g_masks_ready) {
        inputhook_poll();
    }
}

static DWORD WINAPI worker(LPVOID param) {
    (void)param;
    if (!g_logged_worker) {
        log_line("worker started");
        g_logged_worker = 1;
    }
    while (!g_stop) {
        gamehook_tick();
        Sleep(g_masks_ready ? 100 : 50);
    }
    return 0;
}

void gamehook_set_config(const PadConfig *cfg) {
    if (!g_lock_ready || !cfg) {
        return;
    }
    EnterCriticalSection(&g_lock);
    g_cfg = *cfg;
    if (g_masks_ready) {
        apply_all(&g_cfg);
    }
    publish_snapshot();
    LeaveCriticalSection(&g_lock);
}

void gamehook_start(const char *log_path) {
    if (!g_lock_ready) {
        InitializeCriticalSection(&g_lock);
        InitializeCriticalSection(&g_pub_lock);
        g_lock_ready = 1;
        pad_config_defaults(&g_cfg);
        publish_snapshot();
    }
    if (log_path) {
        lstrcpynA(g_log_path, log_path, MAX_PATH);
    }
    if (g_log_path[0]) {
        FILE *fresh = fopen(g_log_path, "wb");
        if (fresh) {
            fclose(fresh);
        }
    }
    log_line("addon loaded, built " __DATE__ " " __TIME__ " UTC");
    if (!g_thread) {
        g_stop = 0;
        g_thread = CreateThread(NULL, 0, worker, NULL, 0, NULL);
        if (!g_thread) {
            log_line("could not start the action-table worker");
        }
    }
}

int gamehook_copy_config(PadConfig *cfg) {
    if (!g_lock_ready || !cfg) {
        return 0;
    }
    EnterCriticalSection(&g_pub_lock);
    *cfg = g_pub_cfg;
    LeaveCriticalSection(&g_pub_lock);
    return 1;
}

int gamehook_copy_masks(KeyMasks *masks) {
    int ready;
    if (!g_lock_ready || !masks) {
        return 0;
    }
    EnterCriticalSection(&g_pub_lock);
    *masks = g_pub_masks;
    ready = g_pub_ready;
    LeaveCriticalSection(&g_pub_lock);
    return ready;
}

int gamehook_touch_original(KeyEntrySnap *snap) {
    int ready;
    if (!snap || !g_lock_ready) {
        return 0;
    }
    EnterCriticalSection(&g_pub_lock);
    *snap = g_pub_touch;
    ready = g_pub_ready;
    LeaveCriticalSection(&g_pub_lock);
    return ready;
}

int gamehook_copy_chords(ChordTable *chords) {
    if (!chords || !g_lock_ready) {
        return 0;
    }
    EnterCriticalSection(&g_pub_lock);
    *chords = g_pub_chords;
    LeaveCriticalSection(&g_pub_lock);
    return chords->ready;
}

int gamehook_default_bind(int action, PadBind *out) {
    int ready;
    if (!out || !g_lock_ready || action < 0 || action >= PAD_ACT_COUNT) {
        return 0;
    }
    EnterCriticalSection(&g_pub_lock);
    *out = g_pub_defaults[action];
    ready = g_pub_default_ready[action];
    LeaveCriticalSection(&g_pub_lock);
    return ready;
}

void gamehook_stop(void) {
    g_stop = 1;
    if (g_thread) {
        WaitForSingleObject(g_thread, 1000);
        CloseHandle(g_thread);
        g_thread = NULL;
    }
}
