#include "inputhook.h"

#include "gamehook.h"
#include "inputsplit.h"
#include "runtime.h"

#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef PADBIND_LITE
#include "codepatch.h"
#include "codesig.h"
#endif

typedef uint32_t(__attribute__((thiscall)) *GetKeyCommonFn)(void *self, int kb, int type, int mode, int pad_id);

static GetKeyCommonFn g_original;
static unsigned char *g_trampoline;
static void *g_target;
static int g_installed;
static int g_logged_miss;
static int g_scan_attempts;
static DWORD g_scan_retry_tick;
static int g_pending_touch;
static int g_pending_type;
static int g_pending_mode;
static int g_pending_pad;

#ifndef PADBIND_LITE
typedef uint8_t(__cdecl *DirectChatFn)(void);

static DirectChatFn g_direct_chat;
static int g_gate_tried;
static DWORD g_menu_chord_tick;
#endif

static int insn_len(const unsigned char *code, int avail) {
    int i = 0;
    int operand16 = 0;
    int address16 = 0;
    unsigned char op;
    if (avail < 1) {
        return 0;
    }
    for (;;) {
        if (i >= avail || i > 4) {
            return 0;
        }
        op = code[i];
        if (op == 0x66) {
            operand16 = 1;
            i++;
            continue;
        }
        if (op == 0x67) {
            address16 = 1;
            i++;
            continue;
        }
        if (op == 0xF0 || op == 0xF2 || op == 0xF3 || op == 0x2E || op == 0x36 || op == 0x3E || op == 0x26 ||
            op == 0x64 || op == 0x65) {
            i++;
            continue;
        }
        break;
    }
    if (i >= avail) {
        return 0;
    }
    op = code[i++];
    if (op == 0x0F) {
        unsigned char op2;
        if (i >= avail) {
            return 0;
        }
        op2 = code[i++];
        if (op2 == 0x80 || (op2 >= 0x81 && op2 <= 0x8F)) {
            return i + 4 <= avail ? i + 4 : 0;
        }
        /* Most two-byte opcodes use a ModRM byte. Reject the uncommon forms. */
        if (op2 == 0x05 || op2 == 0x07 || op2 == 0x31 || op2 == 0xA2 || (op2 >= 0xC8 && op2 <= 0xCF)) {
            return i;
        }
        op = op2;
        goto modrm;
    }
    if ((op >= 0x40 && op <= 0x5F) || op == 0x90 || op == 0xC3 || op == 0xC9 || op == 0xCC || op == 0xF8 ||
        op == 0xF9 || op == 0xFC || op == 0xFD || (op >= 0x91 && op <= 0x97) || op == 0x98 || op == 0x99 ||
        op == 0x9C || op == 0x9D || op == 0x9E || op == 0x9F) {
        return i;
    }
    if (op == 0x6A || op == 0xEB || (op >= 0x70 && op <= 0x7F) || op == 0xCD || op == 0xE0 || op == 0xE1 ||
        op == 0xE2 || op == 0xE3) {
        return i + 1 <= avail ? i + 1 : 0;
    }
    if (op == 0x68 || op == 0xE8 || op == 0xE9 || op == 0xA9) {
        return i + (operand16 ? 2 : 4) <= avail ? i + (operand16 ? 2 : 4) : 0;
    }
    if (op >= 0xB0 && op <= 0xB7) {
        return i + 1 <= avail ? i + 1 : 0;
    }
    if (op >= 0xB8 && op <= 0xBF) {
        return i + (operand16 ? 2 : 4) <= avail ? i + (operand16 ? 2 : 4) : 0;
    }
    if (op == 0xC2 || op == 0xCA) {
        return i + 2 <= avail ? i + 2 : 0;
    }
    if (op == 0xC8) {
        return i + 3 <= avail ? i + 3 : 0;
    }
    if (op == 0x04 || op == 0x0C || op == 0x14 || op == 0x1C || op == 0x24 || op == 0x2C || op == 0x34 || op == 0x3C ||
        op == 0xA8 || op == 0xD4 || op == 0xD5) {
        return i + 1 <= avail ? i + 1 : 0;
    }
    if (op == 0x05 || op == 0x0D || op == 0x15 || op == 0x1D || op == 0x25 || op == 0x2D || op == 0x35 || op == 0x3D ||
        op == 0xA1 || op == 0xA3) {
        return i + (operand16 ? 2 : 4) <= avail ? i + (operand16 ? 2 : 4) : 0;
    }
    if (op == 0x80 || op == 0x82 || op == 0x83 || op == 0xC0 || op == 0xC1 || op == 0xC6 || op == 0x6B) {
        goto modrm_imm8;
    }
    if (op == 0x81 || op == 0xC7 || op == 0x69) {
        goto modrm_imm32;
    }
    if ((op <= 0x3B && (op & 7) <= 3) || (op >= 0x84 && op <= 0x8E) || (op >= 0x88 && op <= 0x8B) || op == 0x8D ||
        op == 0x62 || op == 0x63 || op == 0xD0 || op == 0xD1 || op == 0xD2 || op == 0xD3 || op == 0xFE || op == 0xFF ||
        op == 0xF6 || op == 0xF7) {
        goto modrm;
    }
    return 0;

modrm_imm8:
    {
        int base = i;
        int modrm_len = 0;
        unsigned char modrm;
        if (base >= avail) {
            return 0;
        }
        (void)address16;
        modrm = code[base];
        modrm_len = 1;
        if ((modrm & 0xC0) != 0xC0) {
            int mod = modrm >> 6;
            int rm = modrm & 7;
            if (rm == 4) {
                modrm_len++;
                if (base + modrm_len > avail) {
                    return 0;
                }
                if (mod == 0 && (code[base + 1] & 7) == 5) {
                    modrm_len += 4;
                }
            } else if (mod == 0 && rm == 5) {
                modrm_len += 4;
            }
            if (mod == 1) {
                modrm_len++;
            } else if (mod == 2) {
                modrm_len += 4;
            }
        }
        return base + modrm_len + 1 <= avail ? base + modrm_len + 1 : 0;
    }

modrm_imm32:
    {
        int saved = i;
        int len;
        /* Reuse the imm8 path, then add the wider immediate. */
        unsigned char fake[16];
        int fake_len;
        if (saved >= avail || saved + 8 > (int)sizeof(fake)) {
            return 0;
        }
        fake[0] = 0x83;
        memcpy(fake + 1, code + saved, (size_t)(avail - saved > 12 ? 12 : avail - saved));
        fake_len = insn_len(fake, 13);
        if (fake_len < 3) {
            return 0;
        }
        len = saved + (fake_len - 2) + (operand16 ? 2 : 4);
        return len <= avail ? len : 0;
    }

modrm:
    {
        unsigned char modrm;
        int mod;
        int rm;
        int len = i;
        if (address16 || len >= avail) {
            return 0;
        }
        modrm = code[len++];
        if ((modrm & 0xC0) == 0xC0) {
            return len;
        }
        mod = modrm >> 6;
        rm = modrm & 7;
        if (rm == 4) {
            if (len >= avail) {
                return 0;
            }
            if (mod == 0 && (code[len] & 7) == 5) {
                len += 4;
            }
            len++;
        } else if (mod == 0 && rm == 5) {
            len += 4;
        }
        if (mod == 1) {
            len++;
        } else if (mod == 2) {
            len += 4;
        }
        if (op == 0xF6) {
            if ((modrm & 0x38) == 0) {
                len++;
            }
        } else if (op == 0xF7) {
            if ((modrm & 0x38) == 0) {
                len += operand16 ? 2 : 4;
            }
        }
        return len <= avail ? len : 0;
    }
}

static int copy_prologue(const unsigned char *src, int *stolen) {
    int total = 0;
    while (total < 5) {
        int len = insn_len(src + total, 16 - total);
        if (len <= 0 || total + len > 16) {
            return 0;
        }
        /* A relative branch inside the stolen bytes would need relocation. */
        if (src[total] == 0xE8 || src[total] == 0xE9 || src[total] == 0xEB ||
            (src[total] >= 0x70 && src[total] <= 0x7F) || src[total] == 0x0F) {
            return 0;
        }
        total += len;
    }
    *stolen = total;
    return 1;
}

static int looks_like_get_key(uintptr_t addr) {
    unsigned char bytes[32];
    SIZE_T got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)addr, bytes, sizeof(bytes), &got) || got != sizeof(bytes)) {
        return 0;
    }
    /* MSVC thiscall usually starts by saving the frame or a nonvolatile register. */
    if (bytes[0] == 0x55 || bytes[0] == 0x53 || bytes[0] == 0x56 || bytes[0] == 0x57 || bytes[0] == 0x51 ||
        bytes[0] == 0x83 || bytes[0] == 0x81 || bytes[0] == 0x8B ||
        (bytes[0] == 0x8B && bytes[1] == 0xFF) || (bytes[0] == 0x89 && bytes[1] == 0x4C)) {
        return 1;
    }
    return bytes[0] == 0x8B && bytes[1] == 0xFF;
}

static int immediate_two_at(const unsigned char *code, int avail, int *size) {
    if (avail >= 2 && code[0] == 0x6A && code[1] == 0x02) {
        *size = 2;
        return 1;
    }
    if (avail >= 5 && code[0] == 0x68 && code[1] == 0x02 && code[2] == 0 && code[3] == 0 && code[4] == 0) {
        *size = 5;
        return 1;
    }
    if (avail >= 7 && code[0] == 0xC7 && code[1] == 0x04 && code[2] == 0x24 && code[3] == 0x02 && code[4] == 0 &&
        code[5] == 0 && code[6] == 0) {
        *size = 7;
        return 1;
    }
    if (avail >= 8 && code[0] == 0xC7 && code[1] == 0x44 && code[2] == 0x24 && code[4] == 0x02 && code[5] == 0 &&
        code[6] == 0 && code[7] == 0) {
        *size = 8;
        return 1;
    }
    return 0;
}

static uintptr_t call_target(uintptr_t at, const unsigned char *code, int avail) {
    int32_t rel;
    if (avail < 5 || code[0] != 0xE8) {
        return 0;
    }
    memcpy(&rel, code + 1, sizeof(rel));
    return at + 5 + (uintptr_t)rel;
}

#define MAX_TOUCH_CALLS 2048

typedef struct TouchCall {
    uintptr_t at;
    uintptr_t target;
} TouchCall;

static int collect_touch_calls(const unsigned char *code, uintptr_t start, size_t size, TouchCall *calls, int count) {
    size_t offset;
    for (offset = 0; offset + 16 < size && count < MAX_TOUCH_CALLS; offset++) {
        int imm = 0;
        int look;
        uintptr_t target = 0;
        if (!immediate_two_at(code + offset, (int)(size - offset), &imm)) {
            continue;
        }
        for (look = imm; look + 5 <= (int)(size - offset) && look < imm + 28; look++) {
            target = call_target(start + offset + (uintptr_t)look, code + offset + look, (int)(size - offset - look));
            if (target) {
                break;
            }
        }
        if (!target) {
            continue;
        }
        calls[count].at = start + offset;
        calls[count].target = target;
        count++;
        offset += (size_t)imm - 1;
    }
    return count;
}

static uintptr_t find_get_key_common(void) {
    uintptr_t base = (uintptr_t)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER *dos;
    IMAGE_NT_HEADERS *nt;
    IMAGE_SECTION_HEADER *section;
    TouchCall calls[MAX_TOUCH_CALLS];
    int count = 0;
    int section_index;
    uintptr_t best = 0;
    int best_pairs = 0;
    int i;
    if (!base) {
        return 0;
    }
    dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return 0;
    }
    nt = (IMAGE_NT_HEADERS *)(base + (uintptr_t)dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return 0;
    }
    section = IMAGE_FIRST_SECTION(nt);
    for (section_index = 0; section_index < nt->FileHeader.NumberOfSections; section_index++) {
        uintptr_t start;
        size_t size;
        unsigned char *copy;
        SIZE_T got = 0;
        if (!(section[section_index].Characteristics & IMAGE_SCN_MEM_EXECUTE)) {
            continue;
        }
        start = base + section[section_index].VirtualAddress;
        size = section[section_index].Misc.VirtualSize;
        if (size < 32 || size > 64u * 1024u * 1024u) {
            continue;
        }
        copy = (unsigned char *)VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!copy) {
            continue;
        }
        if (ReadProcessMemory(GetCurrentProcess(), (LPCVOID)start, copy, size, &got) && got > 32) {
            count = collect_touch_calls(copy, start, (size_t)got, calls, count);
        }
        VirtualFree(copy, 0, MEM_RELEASE);
    }
    for (i = 0; i < count; i++) {
        int pairs = 0;
        int j;
        if (!looks_like_get_key(calls[i].target)) {
            continue;
        }
        for (j = 0; j < count; j++) {
            int k;
            if (calls[j].target != calls[i].target) {
                continue;
            }
            for (k = j + 1; k < count; k++) {
                if (calls[k].target == calls[j].target && calls[k].at > calls[j].at &&
                    calls[k].at - calls[j].at <= 96) {
                    pairs++;
                    break;
                }
            }
        }
        if (pairs > best_pairs) {
            best_pairs = pairs;
            best = calls[i].target;
        }
    }
    /* Keyboard and pad updaters each query touch twice for trigger, hold, and release. */
    return best_pairs >= 4 ? best : 0;
}

static int grab_query(int type) {
    PadConfig cfg;
    PadState now;
    PadState before;
    KeyMasks masks;
    KeyEntrySnap original;
    int threshold;
    if (!pad_runtime_game_pad(&now, &before, &threshold)) {
        return 0;
    }
    if (!gamehook_copy_config(&cfg) || !cfg.enabled) {
        return -1;
    }
    if (pad_chord_is_keep(cfg.bind[ACT_GRAB].chord[0])) {
        if (!gamehook_copy_masks(&masks) || !gamehook_touch_original(&original)) {
            return -1;
        }
        return key_snap_query(&original, &masks, type, &now, &before, threshold);
    }
    return pad_bind_query(&cfg.bind[ACT_GRAB], type, &now, &before, threshold);
}

static int chord_shadowed(int kb, int type) {
    ChordTable chords;
    PadState now;
    PadState before;
    const PadState *state;
    if (kb < 0 || kb >= KEY_TABLE_LEN || !pad_runtime_pad_state(&now, &before) || !gamehook_copy_chords(&chords)) {
        return 0;
    }
    state = (type == PAD_GET_REL || type == PAD_GET_OLD) ? &before : &now;
    return chord_table_shadowed(&chords, kb, pad_state_bits(state, chords.trigger_threshold));
}

static int yields_to_touch(int kb, int type) {
    ChordTable chords;
    PadState now;
    PadState before;
    const PadState *state;
    if (!pad_runtime_prompt_up() || !pad_runtime_pad_state(&now, &before) || !gamehook_copy_chords(&chords)) {
        return 0;
    }
    state = (type == PAD_GET_REL || type == PAD_GET_OLD) ? &before : &now;
    return chord_table_yields_to_touch(&chords, kb, pad_state_bits(state, chords.trigger_threshold));
}

static int yields_to_menu_shortcut(int kb, int type) {
    ChordTable chords;
    PadState now;
    PadState before;
    const PadState *state;
    if ((kb != KEY_CHAT && kb != KEY_SELECT) || !pad_runtime_pad_state(&now, &before) ||
        !gamehook_copy_chords(&chords)) {
        return 0;
    }
    state = (type == PAD_GET_REL || type == PAD_GET_OLD) ? &before : &now;
    return chord_table_yields_to_menu_shortcut(&chords, kb, pad_state_bits(state, chords.trigger_threshold));
}

static void log_menu_shortcut(int kb, int type, uint32_t result) {
    static int logged_check;
    static int logged_yield;
    char line[96];
    if (type == PAD_GET_REL && key_is_menu_shortcut(kb)) {
        if (!logged_check) {
            logged_check = 1;
            pad_runtime_log("menu shortcuts: the game is checking them");
        }
        if (result) {
            snprintf(line, sizeof(line), "menu shortcut %02X pressed", kb);
            pad_runtime_log(line);
        }
    } else if (result && !logged_yield && (kb == KEY_CHAT || kb == KEY_SELECT)) {
        logged_yield = 1;
        snprintf(line, sizeof(line), "chat %02X gave way to a menu shortcut on the same buttons", kb);
        pad_runtime_log(line);
    }
}

/* Each place the client reads Ruin Blade is logged once with its binding, and
 * every press it reads is logged with that place, so a log shows whether the
 * firing press reached the client. */
static void log_ruin_blade(uintptr_t caller, uint32_t result, const char *held_back) {
    static uintptr_t sites[4];
    static int site_count;
    char line[160];
    int i;
    for (i = 0; i < site_count && sites[i] != caller; i++) {
    }
    if (i == site_count && site_count < (int)(sizeof(sites) / sizeof(sites[0]))) {
        ChordTable chords;
        char bound[48] = "no controller button";
        sites[site_count++] = caller;
        if (gamehook_copy_chords(&chords) && chords.ready && chords.chord[KEY_RUIN_BLADE][0]) {
            PadChord chord;
            chord.buttons = chords.chord[KEY_RUIN_BLADE][0];
            pad_chord_format(chord, bound, sizeof(bound));
        }
        snprintf(line, sizeof(line), "Ruin Blade: the game reads it at %08lX (bound to %s)", (unsigned long)caller,
                 bound);
        pad_runtime_log(line);
    }
    if (!result) {
        return;
    }
    if (held_back) {
        snprintf(line, sizeof(line), "Ruin Blade press at %08lX held back: %s", (unsigned long)caller, held_back);
    } else {
        snprintf(line, sizeof(line), "Ruin Blade pressed, read at %08lX", (unsigned long)caller);
    }
    pad_runtime_log(line);
}

#define READ_SEEN_SLOTS 4096
#define READ_WATCH_MS 10000u
#define READ_WATCH_LINES 64
#define KEY_JOB_ACTION_5 0x05
#define JOB_HIGH_SCEPTER 11

/* Every distinct key read is remembered quietly. Once Job action 5 fires on
 * High Scepter, reads the game had not made before are logged for a while,
 * which shows what the client asks for while Ruin Blade aims. */
static uint32_t g_read_seen[READ_SEEN_SLOTS];
static DWORD g_read_watch_tick;
static int g_read_watch_lines;

static int read_seen_before(uintptr_t caller, int kb, int type, int mode) {
    uint32_t key = ((uint32_t)caller << 8) ^ ((uint32_t)kb & 0xFFu) ^ ((uint32_t)type << 28) ^ ((uint32_t)mode << 30);
    uint32_t slot;
    int probe;
    if (!key) {
        key = 1;
    }
    slot = (key * 2654435761u) % READ_SEEN_SLOTS;
    for (probe = 0; probe < READ_SEEN_SLOTS; probe++) {
        uint32_t *entry = &g_read_seen[(slot + (uint32_t)probe) % READ_SEEN_SLOTS];
        if (*entry == key) {
            return 1;
        }
        if (!*entry) {
            *entry = key;
            return 0;
        }
    }
    return 1;
}

static void watch_key_reads(uintptr_t caller, int kb, int type, int mode, uint32_t result) {
    static int logged_first;
    static int job5_lines;
    char line[128];
    int seen = read_seen_before(caller, kb, type, mode);
    if (!logged_first) {
        logged_first = 1;
        snprintf(line, sizeof(line), "key reads: first read %02X type %d at %08lX", kb, type, (unsigned long)caller);
        pad_runtime_log(line);
    }
    if (!seen && kb == KEY_JOB_ACTION_5 && job5_lines < 8) {
        job5_lines++;
        snprintf(line, sizeof(line), "job action 5: the game reads it at %08lX type %d mode %d", (unsigned long)caller,
                 type, mode);
        pad_runtime_log(line);
    }
    if (kb == KEY_JOB_ACTION_5 && result && pad_runtime_job() == JOB_HIGH_SCEPTER &&
        (!g_read_watch_tick || GetTickCount() - g_read_watch_tick >= READ_WATCH_MS)) {
        g_read_watch_tick = GetTickCount();
        snprintf(line, sizeof(line), "Ruin Blade: job action 5 read %d at %08lX, watching new key reads for 10 seconds",
                 type, (unsigned long)caller);
        pad_runtime_log(line);
        return;
    }
    if (seen || !g_read_watch_tick || GetTickCount() - g_read_watch_tick >= READ_WATCH_MS ||
        g_read_watch_lines >= READ_WATCH_LINES) {
        return;
    }
    g_read_watch_lines++;
    snprintf(line, sizeof(line), "new key read %02X type %d mode %d at %08lX gave %lu", kb, type, mode,
             (unsigned long)caller, (unsigned long)result);
    pad_runtime_log(line);
}

static uint32_t __attribute__((thiscall)) hooked_get_key(void *self, int kb, int type, int mode, int pad_id) {
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    uint32_t result;
    int paired = g_pending_touch && g_pending_type == type && g_pending_mode == mode && g_pending_pad == pad_id;
    g_pending_touch = 0;
    if (kb == KEY_TOUCH && paired) {
        int grab = grab_query(type);
        if (grab >= 0) {
            return (uint32_t)grab;
        }
    }
    result = g_original(self, kb, type, mode, pad_id);
    if (kb == KEY_TOUCH && !paired) {
        g_pending_touch = 1;
        g_pending_type = type;
        g_pending_mode = mode;
        g_pending_pad = pad_id;
    }
    watch_key_reads(caller, kb, type, mode, result);
    if (kb == KEY_RUIN_BLADE && type == PAD_GET_TRG && mode == 0) {
        const char *held_back = NULL;
        if (result && chord_shadowed(kb, type)) {
            held_back = "a longer chord on the same buttons is held";
        } else if (result && yields_to_touch(kb, type)) {
            held_back = "Interact's prompt is up on the same buttons";
        }
        log_ruin_blade(caller, result, held_back);
        if (held_back) {
            return 0;
        }
    }
    if (result && mode == 0 && (chord_shadowed(kb, type) || yields_to_touch(kb, type))) {
        return 0;
    }
    if (result && mode == 0 && yields_to_menu_shortcut(kb, type)) {
        log_menu_shortcut(kb, type, result);
        return 0;
    }
    if (mode == 0 && type == PAD_GET_REL && key_is_menu_shortcut(kb)) {
        log_menu_shortcut(kb, type, result);
    }
    return result;
}

static int install_hook(uintptr_t target) {
    unsigned char stolen_bytes[16];
    unsigned char jump[5];
    DWORD old_protect;
    int stolen = 0;
    int32_t rel;
    SIZE_T got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)target, stolen_bytes, sizeof(stolen_bytes), &got) ||
        got != sizeof(stolen_bytes) || !copy_prologue(stolen_bytes, &stolen)) {
        return 0;
    }
    g_trampoline = (unsigned char *)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_trampoline) {
        return 0;
    }
    memcpy(g_trampoline, stolen_bytes, (size_t)stolen);
    g_trampoline[stolen] = 0xE9;
    rel = (int32_t)((target + (uintptr_t)stolen) - ((uintptr_t)g_trampoline + (uintptr_t)stolen + 5));
    memcpy(g_trampoline + stolen + 1, &rel, sizeof(rel));
    g_original = (GetKeyCommonFn)g_trampoline;
    if (!VirtualProtect((void *)target, (SIZE_T)stolen, PAGE_EXECUTE_READWRITE, &old_protect)) {
        return 0;
    }
    jump[0] = 0xE9;
    rel = (int32_t)((uintptr_t)hooked_get_key - (target + 5));
    memcpy(jump + 1, &rel, sizeof(rel));
    memcpy((void *)target, jump, sizeof(jump));
    if (stolen > 5) {
        memset((void *)(target + 5), 0x90, (size_t)(stolen - 5));
    }
    VirtualProtect((void *)target, (SIZE_T)stolen, old_protect, &old_protect);
    FlushInstructionCache(GetCurrentProcess(), (void *)target, (SIZE_T)stolen);
    g_target = (void *)target;
    g_installed = 1;
    return 1;
}

#ifndef PADBIND_LITE
/* True while a controller menu shortcut is held, and briefly after it is
 * released so the client's own release check still sees the gate open. */
static int menu_chord_active(void) {
    ChordTable chords;
    PadState now;
    PadState before;
    uint16_t held_now;
    uint16_t held_before;
    int kb;
    if (!pad_runtime_pad_state(&now, &before) || !gamehook_copy_chords(&chords) || !chords.ready) {
        return 0;
    }
    held_now = pad_state_bits(&now, chords.trigger_threshold);
    held_before = pad_state_bits(&before, chords.trigger_threshold);
    for (kb = KEY_MENU_SHORTCUT_FIRST; kb <= KEY_MENU_SHORTCUT_LAST; kb++) {
        int i;
        for (i = 0; i < PAD_CHORD_ALT; i++) {
            uint16_t chord = chords.chord[kb][i];
            if (chord && ((held_now & chord) == chord || (held_before & chord) == chord)) {
                g_menu_chord_tick = GetTickCount();
                return 1;
            }
        }
    }
    return g_menu_chord_tick && GetTickCount() - g_menu_chord_tick < 300;
}

/* Direct Chat keeps typed letters from opening menus, so it only stands aside
 * for a menu shortcut on the controller. */
static uint8_t __cdecl menu_shortcut_gate(void) {
    static int logged;
    uint8_t direct = g_direct_chat();
    if (!direct || !menu_chord_active()) {
        return direct;
    }
    if (!logged) {
        logged = 1;
        pad_runtime_log("menu shortcuts: Direct Chat stands aside for a controller shortcut");
    }
    return 0;
}

static void install_menu_gate(void) {
    uintptr_t hit = 0;
    uint8_t *code;
    X86Stub stub;
    if (g_gate_tried) {
        return;
    }
    g_gate_tried = 1;
    if (gamehook_find_code(SIG_MENU_SHORTCUT_GATE, NULL, NULL, &hit) != 1) {
        pad_runtime_log("menu shortcuts: Direct Chat check not found, controller shortcuts need Direct Chat off");
        return;
    }
    g_direct_chat = (DirectChatFn)(uintptr_t)x86_rel_target((const uint8_t *)(hit + SIG_MENU_SHORTCUT_GATE_CALL),
                                                             (uint32_t)(hit + SIG_MENU_SHORTCUT_GATE_CALL));
    code = code_stub_space(16);
    if (!code || !code_executable((uint32_t)(uintptr_t)g_direct_chat)) {
        pad_runtime_log("menu shortcuts: Direct Chat check could not be hooked");
        return;
    }
    x86_init(&stub, code, 16, (uint32_t)(uintptr_t)code);
    x86_call(&stub, (uint32_t)(uintptr_t)menu_shortcut_gate);
    x86_jmp(&stub, (uint32_t)(hit + SIG_MENU_SHORTCUT_GATE_LEN));
    if (!code_finish_stub(&stub) || !code_patch_jmp(hit, SIG_MENU_SHORTCUT_GATE_LEN, (uint32_t)(uintptr_t)code)) {
        pad_runtime_log("menu shortcuts: Direct Chat check could not be hooked");
        return;
    }
    pad_runtime_log("menu shortcuts: controller shortcuts work with Direct Chat on");
}
#endif

void inputhook_poll(void) {
    uintptr_t target;
    char line[96];
    if (g_installed) {
        return;
    }
    if (g_scan_attempts >= 3) {
        return;
    }
    if (g_scan_retry_tick && GetTickCount() - g_scan_retry_tick < 2000) {
        return;
    }
    g_scan_attempts++;
    g_scan_retry_tick = GetTickCount();
    target = find_get_key_common();
    if (!target) {
        if (!g_logged_miss && g_scan_attempts >= 3) {
            pad_runtime_log("grab split hook not found");
            g_logged_miss = 1;
        }
        return;
    }
    if (!install_hook(target)) {
        pad_runtime_log("grab split hook could not be installed");
        g_scan_attempts = 3;
        return;
    }
    snprintf(line, sizeof(line), "grab split hook installed at=%08lX", (unsigned long)target);
    pad_runtime_log(line);
#ifndef PADBIND_LITE
    install_menu_gate();
#endif
}

int inputhook_ready(void) {
    return g_installed;
}
