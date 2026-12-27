#include "../src/capture.h"
#include "../src/codesig.h"
#include "../src/config.h"
#include "../src/inputsplit.h"
#include "../src/keytable.h"
#include "../src/menutable.h"
#include "../src/padbind.h"
#include "../src/x86stub.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fails;

static void expect(int cond, const char *msg) {
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        g_fails++;
    }
}

typedef struct FakeMem {
    unsigned char *bytes;
    size_t size;
} FakeMem;

static int fake_read(void *ctx, uintptr_t addr, void *dst, size_t size) {
    FakeMem *mem = (FakeMem *)ctx;
    if (addr + size < addr || addr + size > mem->size) {
        return 0;
    }
    memcpy(dst, mem->bytes + addr, size);
    return 1;
}

static uintptr_t g_write_addrs[8];
static int g_write_count;

static int fake_write(void *ctx, uintptr_t addr, const void *src, size_t size) {
    FakeMem *mem = (FakeMem *)ctx;
    if (addr + size < addr || addr + size > mem->size) {
        return 0;
    }
    if (g_write_count < (int)(sizeof(g_write_addrs) / sizeof(g_write_addrs[0]))) {
        g_write_addrs[g_write_count++] = addr;
    }
    memcpy(mem->bytes + addr, src, size);
    return 1;
}

static void put_u32(unsigned char *bytes, size_t addr, uint32_t value) {
    memcpy(bytes + addr, &value, 4);
}

static void put_u16(unsigned char *bytes, size_t addr, uint16_t value) {
    memcpy(bytes + addr, &value, 2);
}

static uint32_t get_u32(unsigned char *bytes, size_t addr) {
    uint32_t value;
    memcpy(&value, bytes + addr, 4);
    return value;
}

static uint16_t get_u16(unsigned char *bytes, size_t addr) {
    uint16_t value;
    memcpy(&value, bytes + addr, 2);
    return value;
}

static void test_option_signatures(void) {
    static const unsigned char load[] = {
        0x90, 0x68, 0x81, 0x00, 0x00, 0x00, 0x8D, 0x86, 0xD8, 0x07, 0x00, 0x00, 0x68, 0x10, 0x20, 0x30, 0x40,
        0x50, 0xE8, 0x00, 0x00, 0x00, 0x00, 0x83, 0xC4, 0x0C, 0x84, 0xC0, 0x0F, 0x95, 0xC0, 0x5E, 0xC3};
    static const unsigned char label[] = {
        0xE8, 0x5B, 0xA9, 0xFF, 0xFF, 0x83, 0xE8, 0x0C, 0x74, 0x0A, 0x48, 0x75, 0x0C, 0xBB, 0x59, 0x01, 0x00, 0x00,
        0xEB, 0x05, 0xBB, 0x57, 0x01, 0x00, 0x00, 0x8B, 0x0D, 0xA0, 0x44, 0x20, 0x02};
    static const unsigned char press[] = {
        0x8B, 0x44, 0x24, 0x28, 0x8B, 0x00, 0x2D, 0xD6, 0x00, 0x00, 0x00, 0x0F, 0x84, 0xA6, 0x00, 0x00, 0x00,
        0x2D, 0x80, 0x00, 0x00, 0x00, 0x74, 0x7B, 0x83, 0xE8, 0x02, 0x0F, 0x85, 0xB9, 0x00, 0x00, 0x00};
    static const unsigned char message[] = {
        0xE9, 0x7B, 0xEF, 0xA2, 0x03, 0x90, 0x90, 0x75, 0x08, 0xB8, 0xD0, 0x28, 0xAE, 0x01, 0xC2, 0x08, 0x00,
        0x56, 0x8B, 0x74, 0x24, 0x08, 0x85, 0xF6};
    size_t at = 0;
    uint32_t value;

    expect(code_find_unique(load, sizeof(load), SIG_OPTION_LOAD, &at) && at == 1, "option setup tail matches");
    memcpy(&value, load + at + SIG_OPTION_LOAD_MESSAGE_SLOT, 4);
    expect(value == 0x7D8, "option setup names the message slot");
    memcpy(&value, load + at + SIG_OPTION_LOAD_PATH, 4);
    expect(value == 0x40302010, "option setup names the message path");
    expect(load[at + SIG_OPTION_LOAD_HOOK] == 0x83 && load[at + SIG_OPTION_LOAD_HOOK + SIG_OPTION_LOAD_HOOK_LEN] == 0x0F,
           "option setup hook covers add esp and test al");

    expect(code_find_unique(label, sizeof(label), SIG_OPTION_LABEL, &at) && at == 0, "option caption switch matches");
    memcpy(&value, label + SIG_OPTION_LABEL_OTHER, 4);
    expect(value == 0x159, "caption switch names the vocation caption");
    memcpy(&value, label + SIG_OPTION_LABEL_CUSTOMIZE, 4);
    expect(value == 0x157, "caption switch names Customize");
    expect(label[SIG_OPTION_LABEL_HOOK + SIG_OPTION_LABEL_HOOK_LEN] == 0x8B, "caption hook resumes at the lookup");

    expect(code_find_unique(press, sizeof(press), SIG_OPTION_PRESS, &at) && at == 0, "option press switch matches");
    expect(press[SIG_OPTION_PRESS_SLOT_DISP] == 0x28, "press switch names the slot pointer");
    expect(press[SIG_OPTION_PRESS_HOOK] == 0x83 && SIG_OPTION_PRESS_HOOK + SIG_OPTION_PRESS_HOOK_LEN == sizeof(press),
           "press hook covers sub and jne");
    expect(x86_rel_target(press + SIG_OPTION_PRESS_SKIP_REL, 0xF41107 + SIG_OPTION_PRESS_SKIP_REL) == 0xF411E1,
           "press skip target decodes");

    expect(code_find_unique(message, sizeof(message), SIG_GUI_MESSAGE, &at) && at == 0,
           "message lookup with Revival's jump matches");
    expect(x86_rel_target(message + 1, 0xB797A1) == 0x45A8720, "message lookup chain target decodes");
}

static void test_x86stub(void) {
    unsigned char code[64];
    unsigned char site[9];
    X86Stub stub;
    size_t fwd;
    static const unsigned char cmp_ebx[] = {0x81, 0xFB};

    x86_init(&stub, code, sizeof(code), 0x1000);
    x86_bytes(&stub, cmp_ebx, sizeof(cmp_ebx));
    x86_u32(&stub, 0x5000);
    fwd = x86_jcc_forward(&stub, X86_JE);
    x86_jmp(&stub, 0x2000);
    x86_bind(&stub, fwd);
    x86_call(&stub, 0x0F00);
    x86_jcc(&stub, X86_JNE, 0x1000);
    expect(!stub.failed && stub.len == 6 + 6 + 5 + 5 + 6, "stub length");
    expect(code[0] == 0x81 && code[1] == 0xFB && get_u32(code, 2) == 0x5000, "cmp ebx, imm32");
    expect(code[6] == 0x0F && code[7] == 0x84 && get_u32(code, 8) == 5, "forward je skips the jmp");
    expect(code[12] == 0xE9 && x86_rel_target(code + 13, 0x100D) == 0x2000, "jmp rel32");
    expect(code[17] == 0xE8 && x86_rel_target(code + 18, 0x1012) == 0x0F00, "call rel32 backwards");
    expect(code[22] == 0x0F && code[23] == 0x85 && x86_rel_target(code + 24, 0x1018) == 0x1000, "jne rel32");

    x86_init(&stub, code, 4, 0x1000);
    x86_jmp(&stub, 0x2000);
    expect(stub.failed, "overflowing stub fails");

    memset(site, 0xCC, sizeof(site));
    expect(x86_patch_jmp(site, 0xF4111F, sizeof(site), 0x500000), "patch jmp");
    expect(site[0] == 0xE9 && x86_rel_target(site + 1, 0xF41120) == 0x500000 && site[5] == 0x90 && site[8] == 0x90,
           "patched site jumps and pads with nops");
    expect(!x86_patch_jmp(site, 0, 4, 0), "a jmp needs five bytes");
}

typedef struct FakeMenu {
    unsigned char bytes[0x4000];
    uint32_t next;
    uint32_t freed;
    int allocs;
} FakeMenu;

static int menu_read(void *ctx, uint32_t addr, uint32_t *value) {
    FakeMenu *mem = ctx;
    if (addr < 0x100 || addr + 4 > sizeof(mem->bytes)) {
        return 0;
    }
    *value = get_u32(mem->bytes, addr);
    return 1;
}

static int menu_write(void *ctx, uint32_t addr, uint32_t value) {
    FakeMenu *mem = ctx;
    if (addr < 0x100 || addr + 4 > sizeof(mem->bytes)) {
        return 0;
    }
    put_u32(mem->bytes, addr, value);
    return 1;
}

static uint32_t menu_take(FakeMenu *mem, uint32_t bytes) {
    uint32_t at = mem->next;
    mem->next += (bytes + 15) & ~15u;
    return at;
}

static uint32_t menu_new_row(void *ctx, uint32_t template_row) {
    FakeMenu *mem = ctx;
    uint32_t row = menu_take(mem, 0x24);
    put_u32(mem->bytes, row, get_u32(mem->bytes, template_row));
    return row;
}

static uint32_t menu_alloc(void *ctx, uint32_t bytes) {
    FakeMenu *mem = ctx;
    mem->allocs++;
    return menu_take(mem, bytes);
}

static void menu_free(void *ctx, uint32_t items) {
    ((FakeMenu *)ctx)->freed = items;
}

static uint32_t menu_node(FakeMenu *mem, uint32_t id, uint32_t sort, uint32_t children, uint32_t count,
                          uint32_t spare) {
    uint32_t node = menu_take(mem, 0x24);
    uint32_t items = menu_take(mem, (count + spare) * 4 + 4);
    uint32_t i;
    put_u32(mem->bytes, node, 0xAAAA0000u);
    put_u32(mem->bytes, node + MENU_ROW_SORT, sort);
    put_u32(mem->bytes, node + MENU_NODE_ID, id);
    put_u32(mem->bytes, node + MENU_NODE_CHILDREN + MENU_ARRAY_LENGTH, count);
    put_u32(mem->bytes, node + MENU_NODE_CHILDREN + MENU_ARRAY_MAX, count + spare);
    put_u32(mem->bytes, node + MENU_NODE_CHILDREN + MENU_ARRAY_ITEMS, items);
    for (i = 0; i < count; i++) {
        put_u32(mem->bytes, items + i * 4, children + i * 0x30);
    }
    return node;
}

static uint32_t build_fake_menu(FakeMenu *mem, uint32_t spare, uint32_t calibration_sort, uint32_t trailing) {
    uint32_t rows_base;
    uint32_t ids[] = {68, 69, 23, 72, 214, 999};
    uint32_t row_count = trailing ? 6 : 5;
    uint32_t caption;
    uint32_t other_caption;
    uint32_t tab;
    uint32_t category;
    uint32_t table;
    uint32_t i;
    memset(mem, 0, sizeof(*mem));
    mem->next = 0x100;
    rows_base = mem->next;
    for (i = 0; i < row_count; i++) {
        uint32_t row = menu_take(mem, 0x30);
        put_u32(mem->bytes, row, 0xBBBB0000u);
        put_u32(mem->bytes, row + MENU_ROW_SORT, i == 4 ? calibration_sort : (i < 4 ? i : calibration_sort + 1));
        put_u32(mem->bytes, row + MENU_ROW_ID, ids[i]);
    }
    caption = menu_node(mem, 211, 0, rows_base, row_count, spare);
    other_caption = menu_node(mem, 210, 1, rows_base, 0, 0);
    {
        uint32_t base = mem->next;
        uint32_t a = menu_take(mem, 0x30);
        uint32_t b = menu_take(mem, 0x30);
        memcpy(mem->bytes + a, mem->bytes + other_caption, 0x24);
        memcpy(mem->bytes + b, mem->bytes + caption, 0x24);
        tab = menu_node(mem, 206, 0, base, 2, 0);
    }
    {
        uint32_t base = mem->next;
        uint32_t a = menu_take(mem, 0x30);
        memcpy(mem->bytes + a, mem->bytes + tab, 0x24);
        category = menu_node(mem, 206, 0, base, 1, 0);
    }
    table = menu_take(mem, 0x80);
    {
        uint32_t items = menu_take(mem, 8);
        uint32_t other = menu_node(mem, 2, 0, 0, 0, 0);
        put_u32(mem->bytes, items, other);
        put_u32(mem->bytes, items + 4, category);
        put_u32(mem->bytes, table + MENU_ROOT_CATEGORIES + MENU_ARRAY_LENGTH, 2);
        put_u32(mem->bytes, table + MENU_ROOT_CATEGORIES + MENU_ARRAY_MAX, 2);
        put_u32(mem->bytes, table + MENU_ROOT_CATEGORIES + MENU_ARRAY_ITEMS, items);
    }
    return table;
}

static uint32_t fake_row_at(FakeMenu *mem, uint32_t rows, uint32_t index, uint32_t field) {
    uint32_t items = get_u32(mem->bytes, rows + MENU_ARRAY_ITEMS);
    return get_u32(mem->bytes, get_u32(mem->bytes, items + index * 4) + field);
}

static void test_menutable(void) {
    static FakeMenu mem;
    MenuOps ops = {&mem, menu_read, menu_write, menu_new_row, menu_alloc, menu_free};
    MenuRowSpec spec = {206, 206, 211, 214, 0x5000, MENU_CTRL_BUTTON};
    MenuRowSpec missing = spec;
    uint32_t table = build_fake_menu(&mem, 0, 4, 0);
    uint32_t rows = menu_find_rows(&ops, table, &spec);
    uint32_t old_items = get_u32(mem.bytes, rows + MENU_ARRAY_ITEMS);

    expect(rows != 0 && get_u32(mem.bytes, rows + MENU_ARRAY_LENGTH) == 5, "walks to the controller caption");
    expect(menu_add_row(&ops, table, &spec) == MENU_ROW_ADDED, "adds the Button Config row");
    expect(get_u32(mem.bytes, rows + MENU_ARRAY_LENGTH) == 6 && get_u32(mem.bytes, rows + MENU_ARRAY_MAX) == 6,
           "row array grows by one");
    expect(mem.allocs == 1 && mem.freed == old_items && get_u32(mem.bytes, rows + MENU_ARRAY_ITEMS) != old_items,
           "full row array moves to new storage and frees the old");
    expect(fake_row_at(&mem, rows, 4, MENU_ROW_ID) == 214 && fake_row_at(&mem, rows, 5, MENU_ROW_ID) == 0x5000,
           "new row sits right after Calibration");
    expect(fake_row_at(&mem, rows, 5, MENU_ROW_SORT) == 5 && fake_row_at(&mem, rows, 5, MENU_ROW_CTRL) == 3,
           "new row sorts after Calibration as a button");
    expect(fake_row_at(&mem, rows, 5, 0) == 0xBBBB0000u, "new row has the row class");
    expect(menu_add_row(&ops, table, &spec) == MENU_ROW_PRESENT && get_u32(mem.bytes, rows + MENU_ARRAY_LENGTH) == 6,
           "a cached table is not extended twice");

    table = build_fake_menu(&mem, 2, 4, 1);
    rows = menu_find_rows(&ops, table, &spec);
    old_items = get_u32(mem.bytes, rows + MENU_ARRAY_ITEMS);
    expect(menu_add_row(&ops, table, &spec) == MENU_ROW_ADDED, "adds into spare capacity");
    expect(mem.allocs == 0 && mem.freed == 0 && get_u32(mem.bytes, rows + MENU_ARRAY_ITEMS) == old_items &&
               get_u32(mem.bytes, rows + MENU_ARRAY_MAX) == 8,
           "spare capacity is used in place");
    expect(fake_row_at(&mem, rows, 5, MENU_ROW_ID) == 0x5000 && fake_row_at(&mem, rows, 6, MENU_ROW_ID) == 999,
           "rows after Calibration shift down");
    expect(fake_row_at(&mem, rows, 6, MENU_ROW_SORT) == 6 && fake_row_at(&mem, rows, 5, MENU_ROW_SORT) == 5,
           "later rows sort after the new one");

    missing.caption = 999;
    expect(menu_add_row(&ops, table, &missing) == MENU_ROW_NO_CAPTION, "missing caption is reported");
    missing = spec;
    missing.after_row = 4242;
    missing.row_id = 0x5001;
    expect(menu_add_row(&ops, table, &missing) == MENU_ROW_NO_ANCHOR, "missing anchor is reported");
    expect(menu_find_rows(&ops, 0, &spec) == 0, "null table has no rows");
    put_u32(mem.bytes, rows + MENU_ARRAY_LENGTH, 100000);
    expect(menu_add_row(&ops, table, &missing) == MENU_ROW_BAD_TABLE, "absurd row count is rejected");
}

static void test_key_config_signatures(void) {
    /* Bytes from the PC client at each hook site, with the calls each hook resolves. */
    {
        static const uint8_t code[] = {
            0x83, 0xEC, 0x24, 0x53, 0x55, 0x8B, 0x6C, 0x24, 0x30, 0x56, 0x8B, 0xF1, 0x8B, 0xCD, 0x89, 0x74, 0x24,
            0x0C, 0x32, 0xDB, 0xE8, 0x17, 0xB9, 0x82, 0x00, 0x84, 0xC0, 0x0F, 0x84, 0x86, 0x00, 0x00, 0x00, 0x8B,
            0x86, 0x80, 0x00, 0x00, 0x00, 0x89, 0x44, 0x24, 0x18, 0x57, 0x8D, 0x44, 0x24, 0x14, 0x8D, 0x9E, 0x84,
            0x00, 0x00, 0x00, 0x50, 0x8B, 0xCD, 0xC7, 0x44, 0x24, 0x18, 0x10, 0xE4, 0xB1, 0x01, 0x89, 0x5C, 0x24,
            0x1C, 0xE8, 0xD6, 0x95, 0x95, 0x00, 0x8B, 0xCD, 0xE8, 0xCF, 0x87, 0x95, 0x00, 0x8B, 0xCD, 0x8B, 0xF8,
            0xE8, 0x56, 0x87, 0x95, 0x00, 0x8B, 0xCD, 0x8B, 0xF0, 0xE8, 0x6D, 0x87, 0x95, 0x00, 0x89, 0x44, 0x24,
            0x28, 0x8D, 0x44, 0x24, 0x20, 0x50, 0x8B, 0xCD, 0xC7, 0x44, 0x24, 0x24, 0x20, 0xE4, 0xB1, 0x01, 0x89,
            0x5C, 0x24, 0x28, 0x89, 0x74, 0x24, 0x30, 0x89, 0x7C, 0x24, 0x34, 0xE8, 0x29, 0x9A, 0x95, 0x00, 0x8B,
            0x44, 0x24, 0x10, 0x83, 0xC0, 0x7C, 0x50, 0x8B, 0xCD, 0xE8, 0x9A, 0x98, 0x95, 0x00, 0x8B, 0xCD, 0xE8,
            0x03, 0xBF, 0x82, 0x00, 0x5F, 0x5E, 0x5D
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_SHOW, &at) && at == 0, "SIG_KC_SHOW matches the client bytes");
        expect(x86_rel_target(code + SIG_KC_SHOW_IS_SHOWABLE, 0x0055D3B0u + SIG_KC_SHOW_IS_SHOWABLE) == 0x00D88CE0u, "SIG_KC_SHOW_IS_SHOWABLE resolves");
        expect(x86_rel_target(code + SIG_KC_SHOW_SET_CATEGORIES, 0x0055D3B0u + SIG_KC_SHOW_SET_CATEGORIES) == 0x00EB69D0u, "SIG_KC_SHOW_SET_CATEGORIES resolves");
        expect(x86_rel_target(code + SIG_KC_SHOW_SET_KEYS, 0x0055D3B0u + SIG_KC_SHOW_SET_KEYS) == 0x00EB6E60u, "SIG_KC_SHOW_SET_KEYS resolves");
        expect(x86_rel_target(code + SIG_KC_SHOW_SET_HANDLER, 0x0055D3B0u + SIG_KC_SHOW_SET_HANDLER) == 0x00EB6CE0u, "SIG_KC_SHOW_SET_HANDLER resolves");
        expect(x86_rel_target(code + SIG_KC_SHOW_SHOW, 0x0055D3B0u + SIG_KC_SHOW_SHOW) == 0x00D89350u, "SIG_KC_SHOW_SHOW resolves");
    }
    {
        static const uint8_t code[] = {
            0x83, 0xEC, 0x24, 0x53, 0x56, 0x57, 0x8B, 0xF9, 0x8B, 0x0D, 0xB4, 0x45, 0x20, 0x02, 0x8B, 0x81, 0x7C,
            0x13, 0x00, 0x00, 0xC1, 0xE0, 0x0A, 0x8B, 0xB4, 0x08, 0xA0, 0x01, 0x00, 0x00, 0x8B, 0x01, 0xFF, 0x50,
            0x30, 0x85, 0xC6, 0x74, 0x63, 0x6A, 0x03, 0x8B, 0xCF, 0xE8, 0x50, 0x15, 0x00, 0x00, 0x8B, 0x8F, 0x90,
            0x24, 0x00, 0x00, 0x66, 0x8B, 0x97, 0xC0, 0x25, 0x00, 0x00, 0x66, 0x8B, 0xB7, 0xC2, 0x25, 0x00, 0x00,
            0x85, 0xC9, 0x74, 0x23, 0x8B, 0x89, 0xA8, 0x06, 0x00, 0x00, 0x51, 0x8B, 0xC4, 0x51, 0x66, 0x89, 0x10,
            0x8D, 0x8F, 0x70, 0x23, 0x00, 0x00, 0x66, 0x89, 0x70, 0x02, 0xE8, 0xEC, 0x0D, 0x00, 0x00, 0x5F, 0x5E,
            0x5B, 0x83
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_MOVE_INPUT, &at) && at == 0, "SIG_KC_MOVE_INPUT matches the client bytes");
        expect(x86_rel_target(code + SIG_KC_MOVE_INPUT_SET_MODE, 0x00EB5EA0u + SIG_KC_MOVE_INPUT_SET_MODE) == 0x00EB7420u, "SIG_KC_MOVE_INPUT_SET_MODE resolves");
        expect(x86_rel_target(code + SIG_KC_MOVE_INPUT_SET_KEY, 0x00EB5EA0u + SIG_KC_MOVE_INPUT_SET_KEY) == 0x00EB6CF0u, "SIG_KC_MOVE_INPUT_SET_KEY resolves");
    }
    {
        static const uint8_t code[] = {
            0x83, 0xFB, 0x03, 0x1B, 0xC0, 0x23, 0xC3, 0x8D, 0x88, 0x59, 0x02, 0x00, 0x00, 0x8B, 0x44, 0x24, 0x20,
            0xC1, 0xE1, 0x04, 0x03, 0xCF, 0x51, 0x8B, 0xD4, 0x66, 0x89, 0x02, 0x66, 0x8B, 0x87, 0xC2, 0x25, 0x00,
            0x00, 0x66, 0x89, 0x42, 0x02, 0xE8, 0xDF, 0x07, 0x00, 0x00, 0x8D, 0x87, 0x90, 0x24
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_UNDO_PUSH, &at) && at == 0, "SIG_KC_UNDO_PUSH matches the client bytes");
        expect(x86_rel_target(code + SIG_KC_UNDO_PUSH_CALL, 0x00EB60B5u + SIG_KC_UNDO_PUSH_CALL) == 0x00EB68C0u, "SIG_KC_UNDO_PUSH_CALL resolves");
    }
    {
        static const uint8_t code[] = {
            0x83, 0xEC, 0x44, 0x8B, 0x44, 0x24, 0x48, 0x56, 0x8B, 0xF1, 0xC6, 0x44, 0x24, 0x08, 0x00, 0xC7, 0x44,
            0x24, 0x04, 0x00, 0x00, 0x00, 0x00, 0x66, 0x85, 0xC0, 0x74, 0x55, 0xC1, 0xE8, 0x10, 0xD0
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_ROW_KEY, &at) && at == 0, "SIG_KC_ROW_KEY matches the client bytes");
    }
    {
        static const uint8_t code[] = {
            0x8B, 0x4E, 0x48, 0x85, 0xC9, 0x74, 0x1E, 0x8D, 0x54, 0x24, 0x08, 0x8D, 0x72, 0x01, 0x8D, 0x49, 0x00,
            0x8A, 0x02, 0x42, 0x84, 0xC0, 0x75, 0xF9, 0x2B, 0xD6, 0x52, 0x8D, 0x44, 0x24, 0x0C, 0x50, 0xE8, 0x9C,
            0x65, 0x6D, 0x00, 0x5E, 0x83, 0xC4
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_ROW_TEXT, &at) && at == 0, "SIG_KC_ROW_TEXT matches the client bytes");
        expect(x86_rel_target(code + SIG_KC_ROW_TEXT_CALL, 0x00EB6DEFu + SIG_KC_ROW_TEXT_CALL) == 0x0158D3B0u, "SIG_KC_ROW_TEXT_CALL resolves");
    }
    {
        static const uint8_t code[] = {
            0x33, 0xF6, 0x8D, 0xA4, 0x24, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xB6, 0x14, 0xC3, 0xD2, 0x01, 0x8B, 0x0D,
            0xA0, 0x44, 0x20, 0x02, 0xFF, 0xB7, 0x60, 0x07, 0x00, 0x00, 0xE8, 0x79, 0x15, 0xCC, 0xFF, 0x6A, 0x01,
            0x50, 0x8D, 0x8F, 0x20, 0x0D, 0x00, 0x00, 0xE8, 0x7B, 0xE5, 0xEA, 0xFF, 0x83, 0xC6, 0x04, 0x83, 0xFE,
            0x08, 0x72, 0xD3, 0x6A, 0x02, 0x8D, 0x8F, 0x20, 0x0D, 0x00, 0x00, 0xE8, 0xA6, 0x24, 0xEC, 0xFF, 0x5F,
            0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x1C, 0xC3, 0x68, 0xF6, 0x70, 0xA1, 0x03
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_SORT_FILL, &at) && at == 0, "SIG_KC_SORT_FILL matches the client bytes");
        expect(x86_rel_target(code + SIG_KC_SORT_FILL_ADD, 0x00EB8207u + SIG_KC_SORT_FILL_ADD) == 0x00D667B0u, "SIG_KC_SORT_FILL_ADD resolves");
        expect(x86_rel_target(code + SIG_KC_SORT_FILL_VISIBLE, 0x00EB8207u + SIG_KC_SORT_FILL_VISIBLE) == 0x00D7A6F0u, "SIG_KC_SORT_FILL_VISIBLE resolves");
    }
    {
        static const uint8_t code[] = {
            0x83, 0xEC, 0x10, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF9, 0x80, 0xBF, 0x9F, 0x03, 0x00, 0x00, 0x00, 0x0F,
            0x84, 0x5F, 0x01, 0x00, 0x00, 0x8B, 0x87
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_REFRESH_KEYS, &at) && at == 0, "SIG_KC_REFRESH_KEYS matches the client bytes");
    }
    {
        static const uint8_t code[] = {
            0x55, 0x81, 0xEC, 0x04, 0x01, 0x00, 0x00, 0x56, 0x57, 0x8B, 0xBC, 0x24, 0x10, 0x01, 0x00, 0x00, 0x8B,
            0xF1, 0x8D, 0x47, 0xFF, 0x83, 0xF8, 0x0A, 0x0F, 0x87, 0x9F, 0x00, 0x00, 0x00, 0x8B, 0x0D
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_SET_JOB, &at) && at == 0, "SIG_SET_JOB matches the client bytes");
    }
    {
        static const uint8_t code[] = {
            0x8B, 0x0D, 0x18, 0xEF, 0x1A, 0x02, 0xE8, 0x62, 0x8A, 0xBE, 0xFF, 0x5E, 0x5B, 0x85, 0xC0, 0x74, 0x1E,
            0xF6, 0x40, 0x10, 0x01, 0x74, 0x18, 0x50, 0xE8, 0x00, 0x28, 0x53, 0xFF, 0x8B, 0x0D, 0x9C, 0xFA, 0x1A,
            0x02, 0x0F, 0xB6, 0xC0, 0x83, 0xC4, 0x04, 0x50, 0xE8, 0x1E, 0xBA, 0xC4
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_PLAYER_JOB, &at) && at == 0, "SIG_PLAYER_JOB matches the client bytes");
        expect(x86_rel_target(code + SIG_PLAYER_JOB_PLAYER, 0x00F43903u + SIG_PLAYER_JOB_PLAYER) == 0x00B2C370u, "SIG_PLAYER_JOB_PLAYER resolves");
        expect(x86_rel_target(code + SIG_PLAYER_JOB_GET, 0x00F43903u + SIG_PLAYER_JOB_GET) == 0x00476120u, "SIG_PLAYER_JOB_GET resolves");
    }
    {
        static const uint8_t code[] = {
            0x56, 0x8B, 0x74, 0x24, 0x08, 0x85, 0xF6, 0x75, 0x09, 0xB8, 0xD0, 0x28, 0xAE, 0x01, 0x5E, 0xC2, 0x08,
            0x00, 0xFF, 0x74, 0x24, 0x0C, 0x8B, 0xCE, 0xE8, 0x93, 0xFF, 0x97, 0x00, 0x83, 0xF8, 0xFF
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_MESSAGE_BY_KEY, &at) && at == 0, "SIG_MESSAGE_BY_KEY matches the client bytes");
        expect(x86_rel_target(code + SIG_MESSAGE_BY_KEY_INDEX, 0x00B797F0u + SIG_MESSAGE_BY_KEY_INDEX) == 0x014F97A0u, "SIG_MESSAGE_BY_KEY_INDEX resolves");
    }
    {
        static const uint8_t code[] = {
            0x8B, 0x0D, 0x40, 0x00, 0x1B, 0x02, 0x8D, 0x86, 0xD8, 0x81, 0x00, 0x00, 0x50, 0x8D, 0x89, 0x10, 0x34,
            0x01, 0x00, 0xE8, 0x8E, 0x16, 0x5F, 0xFF, 0xC7, 0x86, 0x5C, 0x07, 0x00, 0x00, 0x70, 0x75
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KEY_CONFIG_OPEN, &at) && at == 0, "SIG_KEY_CONFIG_OPEN matches the client bytes");
    }
    {
        static const uint8_t code[] = {
            0x56, 0x8B, 0xF1, 0x33, 0xC9, 0x39, 0x8E, 0xCC, 0x00, 0x00, 0x00, 0x76, 0x26, 0x8D, 0x49, 0x00, 0x8B,
            0x86, 0xD8, 0x00, 0x00, 0x00, 0x8B, 0x04, 0x88, 0x85, 0xC0, 0x74, 0x0D, 0xC7, 0x40, 0x04, 0x00, 0x00,
            0x00, 0x00, 0x66, 0xC7, 0x40, 0x19, 0x00, 0x00, 0x41, 0x3B
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_LIST_RELEASE_SLOTS, &at) && at == 0, "SIG_LIST_RELEASE_SLOTS matches the client bytes");
    }
    {
        static const uint8_t code[] = {
            0x8B, 0x35, 0x40, 0x00, 0x1B, 0x02, 0x81, 0xC6, 0xA8, 0x34, 0x01, 0x00, 0x8B, 0xCE, 0xE8, 0x91, 0x94,
            0xFC, 0xFF, 0x55, 0x8B, 0xCE, 0xC7, 0x46, 0x04, 0x00, 0x00, 0x00, 0x00, 0xE8, 0x72, 0x89, 0xFD, 0xFF,
            0x8A, 0x44, 0x24, 0x13, 0x88, 0x46, 0x7C, 0x8B, 0x44, 0x24, 0x14, 0x88, 0x5E, 0x7D, 0xC7, 0x86, 0x80,
            0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x6A, 0x01, 0x8B, 0xCD, 0xC7, 0x40, 0x88, 0x09, 0x00, 0x00,
            0x00, 0xE8, 0x4A, 0xD1, 0x82, 0x00, 0x5F, 0x5E
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_SUB_MENU, &at) && at == 0, "SIG_KC_SUB_MENU matches the client bytes");
        expect(x86_rel_target(code + SIG_KC_SUB_MENU_OPEN, 0x0055BF2Cu + SIG_KC_SUB_MENU_OPEN) == 0x005348C0u, "SIG_KC_SUB_MENU_OPEN resolves");
        expect(x86_rel_target(code + SIG_KC_SUB_MENU_LOCK, 0x0055BF2Cu + SIG_KC_SUB_MENU_LOCK) == 0x00D890C0u, "SIG_KC_SUB_MENU_LOCK resolves");
        expect((int8_t)code[SIG_KC_SUB_MENU_STATE_DISP] == -0x78 && code[SIG_KC_SUB_MENU_STATE] == 9, "SIG_KC_SUB_MENU state store is read");
    }
    {
        static const uint8_t code[] = {
            0x8B, 0x0D, 0x40, 0x00, 0x1B, 0x02, 0x8D, 0x89, 0xA8, 0x34, 0x01, 0x00, 0xE8, 0xF8, 0x03, 0x00, 0x00,
            0x85, 0xC0, 0x0F, 0x84, 0x9E, 0xFE, 0xFF, 0xFF, 0xC7, 0x43, 0x04, 0x02, 0x00, 0x00, 0x00, 0x83, 0xF8,
            0x01, 0x0F, 0x85, 0x8E, 0xFE, 0xFF, 0xFF, 0x8B, 0xCD, 0xE8, 0xB9, 0xC3, 0x97, 0x00, 0x8B, 0xCD, 0x89,
            0x44, 0x24, 0x10, 0xE8, 0xCE, 0xC4, 0x97, 0x00, 0x8B, 0xCD, 0x89, 0x44, 0x24, 0x18, 0xE8, 0xA3, 0xC6,
            0x97, 0x00, 0x8B, 0xCD, 0x8B, 0xF8, 0xE8, 0x2A, 0xC6, 0x97, 0x00, 0x8B, 0xCD, 0x8B, 0xF0, 0xE8, 0x41,
            0xC6, 0x97, 0x00, 0x8D, 0x8B, 0x84, 0x00, 0x00, 0x00, 0x89, 0x7C, 0x24, 0x2C, 0x8B, 0x7C, 0x24, 0x18,
            0x89, 0x4C, 0x24, 0x20, 0x57, 0x8D, 0x4C, 0x24, 0x20, 0xC7, 0x44, 0x24, 0x20, 0x20, 0xE4, 0xB1, 0x01,
            0x89, 0x44, 0x24, 0x28, 0x89, 0x74, 0x24, 0x2C, 0xE8, 0x95, 0x4C, 0x0C, 0x00, 0x8B, 0x0D, 0x40, 0x00,
            0x1B, 0x02, 0x8B, 0x74, 0x24, 0x10, 0x8B, 0x91, 0x28, 0x35, 0x01, 0x00, 0x83, 0xEA, 0x00, 0x74, 0x24,
            0x4A, 0x74, 0x12, 0x4A, 0x75, 0x2B, 0x50, 0x56, 0x8D, 0x8B, 0x84, 0x00, 0x00, 0x00, 0xE8, 0x8D, 0x52,
            0x0C, 0x00, 0xEB, 0x1C, 0x50, 0x56, 0x8D, 0x8B, 0x84, 0x00, 0x00, 0x00, 0xE8, 0x1E, 0x52, 0x0C, 0x00,
            0xEB, 0x0D, 0x50, 0x56, 0x8D, 0x8B, 0x84, 0x00, 0x00, 0x00, 0xE8, 0x3F, 0x52, 0x0C, 0x00, 0x56, 0x57,
            0x8D, 0x44, 0x24, 0x1C, 0x50, 0x8D, 0x4C, 0x24, 0x28, 0xE8, 0x8F, 0x4B, 0x0C, 0x00, 0x0F, 0xB7, 0x44,
            0x24, 0x14, 0x51, 0x8B, 0xCC, 0x57, 0x66, 0x89, 0x01, 0x0F, 0xB7, 0x44, 0x24, 0x1E, 0x66, 0x89, 0x41,
            0x02, 0x8B, 0xCD, 0xE8, 0x43, 0xD8, 0x97, 0x00, 0x8D, 0x44, 0x24, 0x1C, 0x50, 0x8B, 0xCD, 0xE8, 0x17,
            0xDD, 0x97, 0x00, 0x8B, 0xCB, 0x56, 0x55, 0xE8, 0xAE, 0x3F, 0x02, 0x00, 0x33, 0xC0, 0x5F, 0x5E, 0x5D,
            0x5B, 0x83, 0xC4, 0x20, 0xC3
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_SUB_MENU_DONE, &at) && at == 0, "SIG_KC_SUB_MENU_DONE matches the client bytes");
        expect(x86_rel_target(code + SIG_KC_SUB_MENU_DONE_CALL, 0x005394E7u + SIG_KC_SUB_MENU_DONE_CALL) == 0x00EB58D0u, "SIG_KC_SUB_MENU_DONE_CALL resolves");
        at = 1;
        expect(code_find_unique(code + SIG_KC_SUB_MENU_DONE_EXIT, 10, SIG_KC_SUB_MENU_DONE_EXIT_BYTES, &at) && at == 0, "SIG_KC_SUB_MENU_DONE_EXIT lands on the return");
    }
    {
        static const uint8_t code[] = {
            0x55, 0x8B, 0xCB, 0xE8, 0x60, 0x46, 0x02, 0x00, 0x33, 0xC0, 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x20, 0xC3,
            0x55, 0x8B, 0xCB, 0xE8
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_IDLE, &at) && at == 0, "SIG_KC_IDLE matches the client bytes");
        expect(x86_rel_target(code + SIG_KC_IDLE_CALL, 0x005393A8u + SIG_KC_IDLE_CALL) == 0x0055DA10u, "SIG_KC_IDLE_CALL resolves");
        expect(code[SIG_KC_IDLE_HOOK_LEN] == 0x33, "SIG_KC_IDLE_HOOK_LEN ends after the call");
    }
    {
        static const uint8_t code[] = {
            0x53, 0x56, 0x57, 0x8B, 0xD9, 0x33, 0xF6, 0xEB, 0x07, 0x8D, 0xA4, 0x24, 0x00, 0x00, 0x00, 0x00, 0x56, 0x8D,
            0x8B, 0x84, 0x00, 0x00, 0x00, 0xE8, 0x24, 0xD1, 0x0C, 0x00, 0x84, 0xC0, 0x75, 0x12, 0x6A, 0x01, 0x56, 0x8D,
            0x8B, 0x84, 0x00, 0x00, 0x00, 0xE8, 0x82, 0xD0, 0x0C, 0x00, 0x84, 0xC0, 0x75, 0x11, 0x46, 0x83, 0xFE, 0x03,
            0x72, 0xD8, 0x5F, 0x5E, 0xC7, 0x43, 0x04, 0x03, 0x00, 0x00, 0x00
        };
        size_t at = 1;
        expect(code_find_unique(code, sizeof(code), SIG_KC_CLOSE_CHECK, &at) && at == 0, "SIG_KC_CLOSE_CHECK matches the client bytes");
        expect(code[sizeof(code) - 4] == KC_MENU_CLOSING && code[sizeof(code) - 5] == KC_MENU_STATE,
               "the close check writes the closing state");
    }
}

static void test_vocations(void) {
    static PadConfig cfg;
    static PadConfig loaded;
    static PadConfig merged;
    PadBind bind;
    int actions[PAD_ACT_COUNT];
    int count;
    char text[256];
    const char *path = "/tmp/ddo_padbind_voc_test.ini";

    expect(strcmp(pad_voc_name(5), "Shield Sage") == 0 && strcmp(pad_voc_key(5), "ShieldSage") == 0 &&
               strcmp(pad_voc_name(0), "Shared Layout") == 0,
           "vocation ids follow the client's job enum");
    expect(pad_voc_from_key("ElementArcher") == 8 && pad_voc_from_key("High Scepter") == 11 &&
               pad_voc_from_key("Nobody") < 0,
           "vocation keys and names parse");
    expect(strcmp(pad_voc_action_label(4, ACT_JOB1), "Holy Aura") == 0 &&
               strcmp(pad_voc_action_label(5, ACT_JOB2), "Force Burst") == 0 &&
               strcmp(pad_voc_action_label(9, ACT_ELIXIR), "Change Elixir") == 0 &&
               pad_voc_action_label(1, ACT_JOB1) == NULL && pad_voc_action_label(4, ACT_JUMP) == NULL,
           "job rows carry each vocation's own names");
    expect(strcmp(pad_voc_action_label(10, ACT_JOB2), "Attack Boost") == 0 &&
               pad_voc_action_label(10, ACT_ELIXIR) == NULL &&
               strcmp(pad_voc_action_label(8, ACT_SWITCH_ARROWS), "Healing Shroud") == 0 &&
               strcmp(pad_voc_action_label(3, ACT_SHOOT), "Loose") == 0 &&
               strcmp(pad_voc_action_label(10, ACT_JOB3), "Scáth Move") == 0,
           "job rows use the game's skill names on the slot the controller reads");
    expect(strcmp(pad_voc_action_label(2, ACT_SHOOT), "Throw Rope") == 0 &&
               pad_voc_action_label(2, ACT_THROW_ROPE) == NULL && pad_voc_action_label(3, ACT_AIM) == NULL &&
               pad_voc_action_label(8, ACT_STANCE) == NULL,
           "keyboard-only job rows leave the vocation views, and Seeker throws the rope with Job action 12");
    expect(strcmp(pad_voc_action_label(7, ACT_GUARD), "Left Palette") == 0,
           "every vocation keeps both palettes");
    count = pad_voc_job_actions(1, actions, PAD_ACT_COUNT);
    expect(count == 3 && actions[0] == ACT_GUARD && actions[1] == ACT_ATTRACT && actions[2] == ACT_LINKING_THROW,
           "Fighter lists only the job actions it uses");
    expect(pad_voc_job_actions(0, NULL, 0) == pad_tab_action_count(1), "the shared layout lists every job action");
    pad_voc_combined_label(ACT_LINKING_THROW, 0, text, (int)sizeof(text));
    expect(strcmp(text, "(Fi/Se/Wa) Linking Throw") == 0, "shared names are grouped like the client does");
    pad_voc_combined_label(ACT_JOB2, 1, text, (int)sizeof(text));
    expect(strcmp(text, "<COL DAEEF3>(Pr)</COL> Field Shift <COL DAEEF3>(Sh)</COL> Force Burst <COL DAEEF3>(Sp)</COL> Attack Boost <COL DAEEF3>(Hi)</COL> Ruin Blade") == 0,
           "tagged labels use the client's colour tags");

    pad_config_defaults(&cfg);
    pad_bind_parse("X", &bind);
    pad_profile_set(&cfg, 5, ACT_JOB1, &bind);
    pad_bind_parse("None", &bind);
    pad_profile_set(&cfg, 8, ACT_JUMP, &bind);
    expect(pad_profile_overrides(&cfg, 5, ACT_JOB1) && !pad_profile_overrides(&cfg, 4, ACT_JOB1),
           "an override belongs to one vocation");
    expect(pad_profile_bind(&cfg, 4, ACT_JUMP) == &cfg.bind[ACT_JUMP], "other vocations inherit the shared bind");
    pad_config_for_vocation(&cfg, 5, &merged);
    expect(merged.bind[ACT_JOB1].chord[0].buttons == pad_button_bit(BTN_X) &&
               merged.bind[ACT_JUMP].chord[0].buttons == pad_button_bit(BTN_A),
           "merging applies only that vocation's overrides");
    pad_config_for_vocation(&cfg, 0, &merged);
    expect(pad_chord_is_keep(merged.bind[ACT_JOB1].chord[0]), "no vocation leaves the shared binds");

    expect(pad_config_save(path, &cfg) && pad_config_load(path, &loaded), "vocation config round trip");
    expect(pad_profile_overrides(&loaded, 5, ACT_JOB1) &&
               loaded.voc_bind[4][ACT_JOB1].chord[0].buttons == pad_button_bit(BTN_X) &&
               pad_profile_overrides(&loaded, 8, ACT_JUMP) && loaded.voc_bind[7][ACT_JUMP].chord[0].buttons == 0 &&
               !pad_profile_overrides(&loaded, 1, ACT_JUMP),
           "vocation sections save and load");
    pad_profile_clear(&loaded, 5, ACT_JOB1);
    expect(!pad_profile_overrides(&loaded, 5, ACT_JOB1), "clearing an override inherits again");
    remove(path);
}

static void test_action_hud(void) {
    static PadConfig cfg;
    static PadBind defaults[PAD_ACT_COUNT];
    static const int buttons[HUD_GUIDE_COUNT] = {BTN_A, BTN_X, BTN_Y, BTN_B, BTN_LB, BTN_RB, BTN_LT, BTN_RT, BTN_RS};
    static const uint8_t code[] = {0x8B, 0xCD, 0xE8, 0x7A, 0x93, 0x70, 0xFF, 0x68, 0x07, 0x10, 0x00, 0x00,
                                   0x8B, 0xC8, 0xE8, 0x1E, 0xBA, 0xC3, 0xFF, 0x8A, 0xC8, 0x88, 0x4C, 0x24, 0x12};
    static const uint32_t masks[HUD_GUIDE_COUNT] = HUD_GUIDE_MASKS;
    int out[HUD_GUIDE_COUNT];
    size_t at = 1;
    int i;

    {
        static const uint8_t prompt[] = {0x6A, 0x01, 0xFF, 0xB4, 0x9F, 0x00, 0x20, 0x00, 0x00, 0x8B,
                                         0xCF, 0x6A, 0x20, 0xE8, 0xD3, 0xE5, 0xFF, 0xFF};
        size_t hit = 1;
        expect(code_find_unique(prompt, sizeof(prompt), SIG_TOUCH_PROMPT, &hit) && hit == 0 &&
                   prompt[SIG_TOUCH_PROMPT_HOOK_LEN] == 0x8B,
               "SIG_TOUCH_PROMPT matches the client bytes and hooks whole instructions");
    }
    {
        static const uint8_t stance[] = {0x8B, 0x85, 0x7C, 0x26, 0x00, 0x00, 0x85, 0xC0, 0x74, 0x16, 0x80,
                                         0x78, 0x6F, 0x00, 0x74, 0x10, 0x6A, 0x06, 0x53, 0x8B, 0xCF, 0xE8,
                                         0xC0, 0xDA, 0xFF, 0xFF, 0x89, 0x87, 0x4C, 0x09, 0x00, 0x00};
        uint32_t field;
        size_t hit = 1;
        memcpy(&field, stance + SIG_STANCE_GUIDE_HOOK + 2, 4);
        expect(code_find_unique(stance, sizeof(stance), SIG_STANCE_GUIDE, &hit) && hit == 0 &&
                   stance[SIG_STANCE_GUIDE_HOOK] == 0x89 &&
                   SIG_STANCE_GUIDE_HOOK + SIG_STANCE_GUIDE_HOOK_LEN == sizeof(stance) &&
                   field == HUD_GUIDE_TEXT + 4u * HUD_GUIDE_LB,
               "SIG_STANCE_GUIDE hooks the LB guide write");
    }
    expect(code_find_unique(code, sizeof(code), SIG_HUD_GUIDES, &at) && at == 0 &&
               x86_rel_target(code + SIG_HUD_GUIDES_CALL, 0x00D317DFu + SIG_HUD_GUIDES_CALL) == 0x0043AB60u &&
               code[SIG_HUD_GUIDES_HOOK_LEN] == 0x68,
           "SIG_HUD_GUIDES matches the client bytes");
    expect(masks[0] == 0x1000u && masks[6] == 0x0400u && masks[7] == 0x0800u, "guide slots follow the setter's masks");

    pad_config_defaults(&cfg);
    memset(defaults, 0, sizeof(defaults));
    defaults[ACT_MULTI].chord[0].buttons = pad_button_bit(BTN_LT);
    defaults[ACT_QUICKCHAT].chord[0].buttons = pad_button_bit(BTN_RT);
    defaults[ACT_UI_LT].chord[0].buttons = pad_button_bit(BTN_LT);
    expect(pad_guide_actions(&cfg, defaults, 0, buttons, HUD_GUIDE_COUNT, out) >= 2 && out[6] == ACT_MULTI &&
               out[7] == ACT_QUICKCHAT,
           "trigger guides name the shipped trigger actions, not menu rows");

    cfg.bind[ACT_MULTI].chord[0].buttons = 0;
    cfg.bind[ACT_GUARD].chord[0].buttons = pad_button_bit(BTN_RT);
    cfg.bind[ACT_QUICKCHAT].chord[0].buttons = 0;
    pad_guide_actions(&cfg, defaults, 0, buttons, HUD_GUIDE_COUNT, out);
    expect(out[6] == -1 && out[7] == ACT_GUARD, "an unbound trigger shows nothing and a rebound one its new action");

    cfg.palette_chords = 0;
    cfg.bind[ACT_CUSTOM1].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_RT) | pad_button_bit(BTN_X));
    cfg.bind[ACT_CUSTOM2].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_RT) | pad_button_bit(BTN_Y));
    cfg.bind[ACT_CUSTOM3].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_RT) | pad_button_bit(BTN_A));
    cfg.bind[ACT_CUSTOM4].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_RT) | pad_button_bit(BTN_B));
    expect(pad_guide_actions(&cfg, defaults, pad_button_bit(BTN_RT), buttons, HUD_GUIDE_COUNT, out) == 4 &&
               out[0] == ACT_CUSTOM3 && out[1] == ACT_CUSTOM1 && out[2] == ACT_CUSTOM2 && out[3] == ACT_CUSTOM4 &&
               out[7] == -1,
           "holding RT lists every custom skill chorded on it");

    for (i = 0; i < 4; i++) {
        cfg.bind[ACT_SKILL1 + i].chord[0].buttons =
            (uint16_t)(pad_button_bit(BTN_RB) | pad_button_bit(i == 0 ? BTN_X : i == 1 ? BTN_Y : i == 2 ? BTN_A : BTN_B));
    }
    expect(pad_guide_actions(&cfg, defaults, pad_button_bit(BTN_RB), buttons, HUD_GUIDE_COUNT, out) == 4 &&
               out[1] == ACT_SKILL1 && out[2] == ACT_SKILL2 && out[0] == ACT_SKILL3 && out[3] == ACT_SKILL4,
           "holding RB lists every normal skill chorded on it");
    expect(pad_guide_actions(&cfg, defaults, pad_button_bit(BTN_LB), buttons, HUD_GUIDE_COUNT, out) == 0,
           "a modifier that leads no chord leaves the HUD alone");
    defaults[ACT_CUSTOM_EXTRA].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_LB) | pad_button_bit(BTN_A));
    expect(pad_guide_actions(&cfg, defaults, pad_button_bit(BTN_LB), buttons, HUD_GUIDE_COUNT, out) == 0,
           "shipped chords stay the game's to show");
    cfg.enabled = 0;
    expect(pad_guide_actions(&cfg, defaults, pad_button_bit(BTN_RT), buttons, HUD_GUIDE_COUNT, out) == 0 &&
               out[1] == -1,
           "a disabled config names nothing");
    pad_guide_singles(&cfg, defaults, buttons, HUD_GUIDE_COUNT, out);
    expect(out[5] == -1, "a disabled config labels no single buttons");

    pad_config_defaults(&cfg);
    memset(defaults, 0, sizeof(defaults));
    defaults[ACT_JUMP].chord[0].buttons = pad_button_bit(BTN_A);
    defaults[ACT_SKILL1].chord[0].buttons = pad_button_bit(BTN_X);
    defaults[ACT_ATTRACT].chord[0].buttons = pad_button_bit(BTN_RB);
    defaults[ACT_MULTI].chord[0].buttons = pad_button_bit(BTN_LT);
    defaults[ACT_QUICKCHAT].chord[0].buttons = pad_button_bit(BTN_RT);
    pad_guide_singles(&cfg, defaults, buttons, HUD_GUIDE_COUNT, out);
    for (i = 0; i < HUD_GUIDE_COUNT && out[i] < 0; i++) {
    }
    expect(i == HUD_GUIDE_COUNT, "shipped bindings leave every guide to the client");

    cfg.bind[ACT_JOB3].chord[0].buttons = pad_button_bit(BTN_RB);
    pad_guide_singles(&cfg, defaults, buttons, HUD_GUIDE_COUNT, out);
    expect(out[5] == ACT_JOB3 && out[4] == -1, "a job action moved onto RB names RB over its palette");
    cfg.bind[ACT_CAMRESET].chord[0].buttons = pad_button_bit(BTN_RB);
    pad_guide_singles(&cfg, defaults, buttons, HUD_GUIDE_COUNT, out);
    expect(out[5] == -1, "an action the client names on the same button keeps the client's text");
    pad_bind_parse("RS", &cfg.bind[ACT_CAMRESET]);
    cfg.bind[ACT_JOB3].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_RB) | pad_button_bit(BTN_A));
    pad_guide_singles(&cfg, defaults, buttons, HUD_GUIDE_COUNT, out);
    expect(out[5] == -1, "a chord is not a single-button label");
    cfg.bind[ACT_JOB3].chord[0].buttons = pad_button_bit(BTN_B);
    pad_guide_singles(&cfg, defaults, buttons, HUD_GUIDE_COUNT, out);
    expect(out[3] == ACT_JOB3 && pad_guide_on_button(&cfg, defaults, ACT_INTERACT, BTN_B),
           "a job action sharing B with Interact and Grab names B when no prompt shows");
    cfg.bind[ACT_JOB3].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_RB) | pad_button_bit(BTN_A));

    expect(pad_guide_on_button(&cfg, defaults, ACT_MULTI, BTN_LT) && pad_guide_on_button(&cfg, NULL, ACT_QUICKCHAT, BTN_RT),
           "shipped trigger actions sit on their triggers, even before the game's defaults are known");
    defaults[ACT_GUARD].chord[0].buttons = pad_button_bit(BTN_LB);
    expect(pad_guide_on_button(&cfg, defaults, ACT_GUARD, BTN_LB), "the stance guide starts on LB");
    cfg.bind[ACT_GUARD].chord[0].buttons = pad_button_bit(BTN_RB);
    expect(pad_guide_on_button(&cfg, defaults, ACT_GUARD, BTN_RB) &&
               !pad_guide_on_button(&cfg, defaults, ACT_GUARD, BTN_LB),
           "a stance moved to RB moves its guide to RB");
    pad_bind_parse("LB", &cfg.bind[ACT_GUARD]);
    cfg.bind[ACT_MULTI].chord[0].buttons = pad_button_bit(BTN_X);
    cfg.bind[ACT_SKILL1].chord[0].buttons = pad_button_bit(BTN_LB);
    pad_guide_singles(&cfg, defaults, buttons, HUD_GUIDE_COUNT, out);
    expect(!pad_guide_on_button(&cfg, defaults, ACT_MULTI, BTN_LT) && out[1] == ACT_MULTI && out[4] == -1,
           "multi shortcut moved to X names X");
    pad_guide_actions(&cfg, defaults, 0, buttons, HUD_GUIDE_COUNT, out);
    expect(out[6] == -1, "the emptied trigger names nothing");
    cfg.bind[ACT_SKILL1].chord[0].buttons = pad_button_bit(BTN_X);
    pad_guide_singles(&cfg, defaults, buttons, HUD_GUIDE_COUNT, out);
    expect(out[1] == -1, "a skill the player keeps on X keeps the client's text");
}

int main(void) {
    PadConfig cfg;
    PadState state;
    PadChord chord;
    PadBind bind;
    char text[64];

    pad_config_defaults(&cfg);
    expect(cfg.bind[ACT_JUMP].chord[0].buttons == pad_button_bit(BTN_A), "jump defaults to A");
    expect(cfg.bind[ACT_CONFIRM].chord[0].buttons == pad_button_bit(BTN_A), "confirm defaults to A");
    expect(cfg.bind[ACT_CANCEL].chord[0].buttons == pad_button_bit(BTN_B), "cancel defaults to B");
    expect(pad_chord_is_keep(cfg.bind[ACT_CUSTOM1].chord[0]), "custom skills start on the game default");
    expect(pad_action_kb(ACT_INTERACT) == 0x02 && pad_action_kb_count(ACT_INTERACT) == 1,
           "interact writes the field touch slot");
    expect(pad_action_kb_count(ACT_GRAB) == 0 && pad_action_pad_btn(ACT_GRAB) == 0x24,
           "grab writes the lift prompt and no key-custom slot");
    expect(pad_action_kb(ACT_MINIMAP) == 0x69 && pad_action_kb(ACT_MINIMAP_SCALE) == 0x6A,
           "mini-map actions use the client mini-map slots");
    expect(pad_action_from_key("Grab") == ACT_GRAB, "Grab stays its own action");
    expect(pad_action_from_key("DirectChat") < 0 && pad_action_from_key("MapZoomIn") < 0,
           "menu rows the controller cannot use are gone");
    expect(pad_action_kb(ACT_OPEN_MAP) == 0x36 && pad_action_kb(ACT_OPEN_ITEMS) == 0x30 &&
               pad_action_kb(ACT_OPEN_STATUS) == 0x2F && pad_action_kb(ACT_OPEN_CONFIG) == 0x31 &&
               pad_action_from_key("OpenMap") == ACT_OPEN_MAP && pad_action_tab(ACT_OPEN_MAP) == 2,
           "menu shortcuts use the client's shortcut slots on the Tools tab");
    {
        int action;
        int blank = 1;
        for (action = ACT_OPEN_ITEMS; action <= ACT_OPEN_CONFIG; action++) {
            if (cfg.bind[action].chord[0].buttons != 0 || pad_chord_is_keep(cfg.bind[action].chord[0])) {
                blank = 0;
            }
        }
        expect(blank, "menu shortcuts start unbound");
    }
    expect(pad_action_from_key("Multi1") < 0 && pad_action_from_key("Multi12") < 0 &&
               pad_action_kb(ACT_MULTI) == 0x37,
           "keyboard shortcut slots are gone and the controller multi shortcut stays");
    expect(strcmp(pad_tab_label(pad_action_tab(ACT_CHAT)), "Tools") == 0, "chat stays on the Tools tab");
    expect(pad_tab_action_count(0) + pad_tab_action_count(1) + pad_tab_action_count(2) + pad_tab_action_count(3) ==
               PAD_ACT_COUNT,
           "every action belongs to one tab");
    expect(pad_tab_count() == 5 && strcmp(pad_tab_label(PAD_TAB_OPTIONS), "Options") == 0 &&
               pad_tab_action_count(PAD_TAB_OPTIONS) == 0,
           "the Options tab holds options instead of actions");
    expect(cfg.palette_chords == 1 && pad_option_get(&cfg, OPT_PALETTE_CHORDS) == 1 &&
               strcmp(pad_option_key(OPT_PALETTE_CHORDS), "PaletteChords") == 0 &&
               pad_option_hint(OPT_PALETTE_CHORDS)[0] != 0,
           "palette chords for custom skills start on");
    expect(PAD_OPT_COUNT == 1, "the trigger icon option is gone");
    {
        /* Bytes from the PC client's uGUIActionPalette guide update. */
        static const uint8_t code[] = {0x90, 0x90, 0xA1, 0xA0, 0x44, 0x20, 0x02, 0x8B, 0x8F, 0x20, 0x0A, 0x00,
                                       0x00, 0x80, 0xB8, 0xD7, 0x4A, 0x00, 0x00, 0x00, 0x74, 0x1E, 0x85, 0xC9,
                                       0x74, 0x07, 0x6A, 0x00, 0xE8, 0x04, 0xD5, 0x85, 0x00, 0x8B, 0x8F, 0x3C,
                                       0x0A, 0x00, 0x00, 0x85, 0xC9};
        static const uint8_t pad_ext[] = {0x8B, 0x0D, 0xB4, 0x45, 0x20, 0x02, 0x8D, 0x89, 0x78, 0x10, 0x00, 0x00,
                                          0xE8, 0x8B, 0x0D, 0xB4, 0x45, 0x20, 0x02, 0x8D, 0x89, 0x78, 0x10, 0x00,
                                          0x00, 0xE8};
        size_t at = 0;
        uint32_t lt;
        uint32_t rt;
        expect(code_find_unique(code, sizeof(code), SIG_TRIGGER_ICONS, &at) && at == 2, "SIG_TRIGGER_ICONS matches");
        memcpy(&lt, code + at + SIG_TRIGGER_ICONS_LT, 4);
        memcpy(&rt, code + at + SIG_TRIGGER_ICONS_RT, 4);
        expect(lt == 0xA20u && rt == 0xA3Cu &&
                   x86_rel_target(code + at + SIG_TRIGGER_ICONS_SET_VISIBLE,
                                  0x00D3177Du + SIG_TRIGGER_ICONS_SET_VISIBLE) == 0x0158ECA0u,
               "the trigger icon signature gives both icons and setVisible");
        expect(code_find(code, sizeof(code) - 8, SIG_TRIGGER_ICONS, 0) < 0, "a cut-off signature does not match");
        expect(code_find(pad_ext, sizeof(pad_ext), SIG_PAD_EXT, 0) == 0 &&
                   code_find(pad_ext, sizeof(pad_ext), SIG_PAD_EXT, 1) == 13 &&
                   !code_find_unique(pad_ext, sizeof(pad_ext), SIG_PAD_EXT, NULL),
               "repeated signatures are found in order and are not unique");
        expect(code_find(code, sizeof(code), "GG 00", 0) < 0 && code_find(code, sizeof(code), "?? 90", 0) < 0,
               "malformed and leading-wildcard patterns match nothing");
    }
    {
        PadConfig chords;
        PadBind effective;
        pad_config_defaults(&chords);
        expect(pad_palette_action(ACT_CUSTOM1) == ACT_GUARD && pad_palette_action(ACT_CUSTOM2) == ACT_GUARD &&
                   pad_palette_action(ACT_CUSTOM3) == ACT_ATTRACT && pad_palette_action(ACT_CUSTOM4) == ACT_ATTRACT &&
                   pad_palette_action(ACT_JUMP) < 0,
               "custom skills 1-2 follow the left palette and 3-4 follow the right palette");
        expect(!pad_effective_bind(&chords, ACT_CUSTOM1, pad_button_bit(BTN_X), &effective),
               "default skills with default palettes stay on the game's own entries");
        pad_bind_parse("X", &chords.bind[ACT_CUSTOM1]);
        pad_bind_parse("Y", &chords.bind[ACT_CUSTOM3]);
        expect(pad_effective_bind(&chords, ACT_CUSTOM1, 0, &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_LB) | pad_button_bit(BTN_X)),
               "custom skill 1 on X becomes LB+X");
        expect(pad_effective_bind(&chords, ACT_CUSTOM3, 0, &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_RB) | pad_button_bit(BTN_Y)),
               "custom skill 3 on Y becomes RB+Y");
        pad_bind_parse("LT", &chords.bind[ACT_GUARD]);
        pad_bind_parse("RB+X", &chords.bind[ACT_CUSTOM1]);
        expect(pad_effective_bind(&chords, ACT_CUSTOM1, 0, &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_LT) | pad_button_bit(BTN_X)),
               "the left palette bind replaces the modifiers recorded on custom skill 1");
        pad_effective_format(&chords, ACT_CUSTOM1, text, (int)sizeof(text));
        expect(strcmp(text, "LT+X") == 0, "the menu shows the chord the game will use");
        chords.bind[ACT_CUSTOM2].chord[0].buttons = PAD_CHORD_DEFAULT;
        expect(pad_effective_bind(&chords, ACT_CUSTOM2, pad_button_bit(BTN_Y), &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_LT) | pad_button_bit(BTN_Y)),
               "a default custom skill keeps its own button and follows a moved palette");
        pad_effective_format(&chords, ACT_CUSTOM2, text, (int)sizeof(text));
        expect(strcmp(text, "LT+Default") == 0, "a default custom skill shows the palette it follows");
        chords.bind[ACT_CUSTOM4].chord[0].buttons = 0;
        expect(pad_effective_bind(&chords, ACT_CUSTOM4, 0, &effective) && effective.chord[0].buttons == 0,
               "an unbound custom skill stays unbound");
        pad_bind_parse("A", &chords.bind[ACT_GUARD]);
        expect(pad_effective_bind(&chords, ACT_CUSTOM1, 0, &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_RB) | pad_button_bit(BTN_X)),
               "a palette on a face button leaves the custom skill bind as recorded");
        pad_bind_parse("LT", &chords.bind[ACT_GUARD]);
        chords.palette_chords = 0;
        expect(pad_effective_bind(&chords, ACT_CUSTOM1, 0, &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_RB) | pad_button_bit(BTN_X)),
               "with the option off custom skills use their binds as recorded");
        expect(!pad_effective_bind(&chords, ACT_CUSTOM2, pad_button_bit(BTN_Y), &effective),
               "with the option off default custom skills stay on the game's own entries");
    }
    {
        int action;
        int hints_ok = 1;
        for (action = 0; action < PAD_ACT_COUNT; action++) {
            const char *hint = pad_action_hint(action);
            const char *dot = hint ? strchr(hint, '.') : NULL;
            if (action >= ACT_GUARD && action <= ACT_KEEN_SIGHT) {
                if (!hint || !hint[0] || !strchr(hint, ':')) {
                    hints_ok = 0;
                }
                continue;
            }
            if (!hint || !hint[0] || !dot || dot[1] != 0 || strchr(dot + 1, '.')) {
                hints_ok = 0;
            }
        }
        expect(hints_ok, "every action has a tooltip");
        expect(strcmp(pad_action_label(ACT_GUARD), "Left Palette") == 0 &&
                   strcmp(pad_action_label(ACT_ATTRACT), "Right Palette") == 0 &&
                   strcmp(pad_action_label(ACT_KEEN_SIGHT), "Job action 16") == 0,
               "job tab rows use generic job action names");
        expect(strncmp(pad_action_hint(ACT_GUARD), "Hold this to show the left custom-skill palette.\n", 49) == 0 &&
                   strncmp(pad_action_hint(ACT_ATTRACT), "Hold this to show the right custom-skill palette.\n", 50) == 0,
               "palette modifiers stay at the top of the shared job action tooltips");
        expect(cfg.bind[ACT_GUARD].chord[0].buttons == pad_button_bit(BTN_LB) &&
                   cfg.bind[ACT_ATTRACT].chord[0].buttons == pad_button_bit(BTN_RB),
               "left and right palette modifiers default to LB and RB");
        expect(strstr(pad_action_hint(ACT_GUARD), "Fighter: Guard") != NULL &&
                   strstr(pad_action_hint(ACT_GUARD), "Seeker: Rope Stance") != NULL &&
                   strstr(pad_action_hint(ACT_GUARD), "Hunter:") == NULL,
               "job action tooltips list only the vocations that use that row");
        expect(strstr(pad_action_hint(ACT_JOB2), "Spirit Lancer: Attack Boost") != NULL &&
                   strstr(pad_action_hint(ACT_LOCKON), "High Scepter: Lock-on") != NULL,
               "job action tooltips name the vocation action on that row");
        expect(strstr(pad_action_hint(ACT_ELIXIR), "Spirit Lancer") == NULL,
               "the controller reads Attack Boost from Job action 5, so Job action 9 is Alchemist only");
        expect(pad_action_hint(ACT_GRAB)[0] != 0 && strstr(pad_action_hint(ACT_MULTI), "shortcut palette") != NULL,
               "grab and multi shortcut tooltips describe those actions");
    }
    expect(pad_chord_parse("Keep", &chord) && pad_chord_is_keep(chord), "older Keep entries still load");
    pad_chord_format(chord, text, (int)sizeof(text));
    expect(strcmp(text, "Default") == 0, "Keep is shown as Default");

    memset(&state, 0, sizeof(state));
    state.buttons = 0x1000;
    expect(pad_bind_down(&cfg.bind[ACT_JUMP], &state, 30), "A fires jump");
    expect(pad_bind_down(&cfg.bind[ACT_CONFIRM], &state, 30), "A also fires confirm");
    expect(!pad_bind_down(&cfg.bind[ACT_CANCEL], &state, 30), "A does not fire cancel");

    expect(pad_chord_parse("LB+X", &chord), "parse LB+X");
    pad_chord_format(chord, text, (int)sizeof(text));
    expect(strcmp(text, "LB+X") == 0, "format LB+X");
    memset(&state, 0, sizeof(state));
    state.buttons = 0x4000;
    expect(!pad_chord_down(chord, &state, 30), "X alone does not fire LB+X");
    state.buttons = 0x4100;
    expect(pad_chord_down(chord, &state, 30), "LB held with X fires the chord");

    {
        PadCapture capture;
        PadChord captured;
        memset(&state, 0, sizeof(state));
        state.buttons = 0x1000;
        pad_capture_start(&capture, 30);
        expect(pad_capture_update(&capture, &state, 1000) == PAD_CAPTURE_WAIT_RELEASE,
               "capture waits for the select press to be released");
        memset(&state, 0, sizeof(state));
        expect(pad_capture_update(&capture, &state, 1100) == PAD_CAPTURE_LISTEN, "capture starts listening after release");
        state.buttons = 0x0100;
        expect(pad_capture_update(&capture, &state, 1400) == PAD_CAPTURE_LISTEN, "holding LB keeps listening");
        state.buttons = 0x4100;
        expect(pad_capture_update(&capture, &state, 1600) == PAD_CAPTURE_DONE,
               "adding X while LB is held confirms the chord at once");
        captured.buttons = capture.chord;
        pad_chord_format(captured, text, (int)sizeof(text));
        expect(strcmp(text, "LB+X") == 0, "held LB and X become the chord LB+X");

        pad_capture_start(&capture, 30);
        memset(&state, 0, sizeof(state));
        pad_capture_update(&capture, &state, 0);
        state.buttons = 0x1000;
        expect(pad_capture_update(&capture, &state, 100) == PAD_CAPTURE_LISTEN, "holding A alone keeps listening");
        memset(&state, 0, sizeof(state));
        expect(pad_capture_update(&capture, &state, 200) == PAD_CAPTURE_DONE, "releasing a single button confirms it");
        captured.buttons = capture.chord;
        pad_chord_format(captured, text, (int)sizeof(text));
        expect(strcmp(text, "A") == 0, "a single press becomes that button");

        pad_capture_start(&capture, 30);
        memset(&state, 0, sizeof(state));
        pad_capture_update(&capture, &state, 0);
        expect(pad_capture_update(&capture, &state, 5000) == PAD_CAPTURE_TIMEOUT,
               "five seconds with no controller input leaves the binding unchanged");

        pad_capture_start(&capture, 30);
        pad_capture_update(&capture, &state, 0);
        state.lt = 200;
        pad_capture_update(&capture, &state, 100);
        state.buttons = 0x1000;
        expect(pad_capture_update(&capture, &state, 200) == PAD_CAPTURE_DONE,
               "pressing A while LT is held confirms at once");
        captured.buttons = capture.chord;
        pad_chord_format(captured, text, (int)sizeof(text));
        expect(strcmp(text, "LT+A") == 0, "held trigger and A become LT+A");
    }

    expect(pad_bind_parse("A|LB+A", &bind), "parse alternate bind");
    pad_bind_format(&bind, text, (int)sizeof(text));
    expect(strcmp(text, "A|LB+A") == 0, "format alternate bind");

    {
        const char *path = "/tmp/ddo_padbind_test.ini";
        PadConfig loaded;
        pad_config_defaults(&cfg);
        cfg.bind[ACT_CUSTOM1].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_LB) | pad_button_bit(BTN_X));
        expect(pad_config_save(path, &cfg), "config save");
        expect(pad_config_load(path, &loaded), "config load");
        expect(loaded.bind[ACT_JUMP].chord[0].buttons == pad_button_bit(BTN_A), "saved jump stays A");
        expect(loaded.bind[ACT_CONFIRM].chord[0].buttons == pad_button_bit(BTN_A), "saved confirm stays A");
        expect(loaded.bind[ACT_CUSTOM1].chord[0].buttons == cfg.bind[ACT_CUSTOM1].chord[0].buttons,
               "saved custom-skill chord reloads");
        expect(loaded.palette_chords == 1, "palette chords save on by default");
        cfg.palette_chords = 0;
        expect(pad_config_save(path, &cfg) && pad_config_load(path, &loaded) && loaded.palette_chords == 0,
               "palette chords can be saved off");
        {
            FILE *old = fopen(path, "w");
            if (old) {
                fputs("[Options]\nHideTriggerIcons=1\nPaletteChords=0\n", old);
                fclose(old);
            }
            expect(pad_config_load(path, &loaded) && loaded.palette_chords == 0,
                   "an old trigger icon setting is ignored");
        }
    }

    {
        enum { PTRS = 0x100, OBJS = 0x400 };
        size_t size = OBJS + KEY_TABLE_LEN * KEY_OBJECT_SIZE;
        FakeMem fake;
        KeyMem mem;
        KeyLayout layout = {5, 12, 16, 20, 44};
        KeyMasks masks;
        KeyEntrySnap original[KEY_TABLE_LEN];
        int index;
        fake.bytes = (unsigned char *)calloc(1, size);
        fake.size = size;
        mem.read = fake_read;
        mem.write = fake_write;
        mem.ctx = &fake;
        for (index = 0; index < KEY_TABLE_LEN; index++) {
            size_t object = OBJS + (size_t)index * KEY_OBJECT_SIZE;
            put_u32(fake.bytes, PTRS + (size_t)index * 4, (uint32_t)object);
            fake.bytes[object + 5] = (unsigned char)index;
            put_u16(fake.bytes, object + 12, 1);
            put_u32(fake.bytes, object + 20, 0);
        }
        put_u32(fake.bytes, OBJS + 0x01 * KEY_OBJECT_SIZE + 16, 0x1000); /* jump A */
        put_u32(fake.bytes, OBJS + 0x3B * KEY_OBJECT_SIZE + 16, 0x1000); /* cancel A */
        put_u32(fake.bytes, OBJS + 0x3C * KEY_OBJECT_SIZE + 16, 0x2000); /* confirm B */
        put_u32(fake.bytes, OBJS + 0x02 * KEY_OBJECT_SIZE + 16, 0x2000); /* interact B */
        put_u32(fake.bytes, OBJS + 0x3E * KEY_OBJECT_SIZE + 16, 0x4000); /* UI X */
        put_u32(fake.bytes, OBJS + 0x3F * KEY_OBJECT_SIZE + 16, 0x8000); /* UI Y */
        put_u32(fake.bytes, OBJS + 0x40 * KEY_OBJECT_SIZE + 16, 0x0100); /* LB */
        put_u32(fake.bytes, OBJS + 0x41 * KEY_OBJECT_SIZE + 16, 0x0200); /* RB */
        put_u32(fake.bytes, OBJS + 0x42 * KEY_OBJECT_SIZE + 16, 0x0400); /* LT */
        put_u32(fake.bytes, OBJS + 0x43 * KEY_OBJECT_SIZE + 16, 0x0800); /* RT */
        put_u32(fake.bytes, OBJS + 0x3D * KEY_OBJECT_SIZE + 16, 0x0010); /* start */
        put_u32(fake.bytes, OBJS + 0x50 * KEY_OBJECT_SIZE + 16, 0x0020); /* back */
        put_u32(fake.bytes, OBJS + 0x7E * KEY_OBJECT_SIZE + 16, 0x2000); /* grab item B */
        put_u32(fake.bytes, OBJS + 0x50 * KEY_OBJECT_SIZE + 16, 0x0020); /* select back */

        expect(key_table_valid(&mem, PTRS, &layout), "fabricated key table validates");
        fake.bytes[OBJS + 5 * KEY_OBJECT_SIZE + 5] = 9;
        expect(!key_table_valid(&mem, PTRS, &layout), "mismatched action index is rejected");
        fake.bytes[OBJS + 5 * KEY_OBJECT_SIZE + 5] = 5;
        fake.bytes[OBJS + 0x13 * KEY_OBJECT_SIZE + 5] = 0;
        fake.bytes[OBJS + 0x15 * KEY_OBJECT_SIZE + 5] = 0;
        expect(key_table_valid(&mem, PTRS, &layout), "unused slots may keep the fallback action index");
        expect(key_table_index_matches(&mem, PTRS, &layout) == KEY_TABLE_BASE_LEN - 2,
               "fallback unused slots are not counted as index matches");
        fake.bytes[OBJS + 0x13 * KEY_OBJECT_SIZE + 5] = 0x13;
        fake.bytes[OBJS + 0x15 * KEY_OBJECT_SIZE + 5] = 0x15;

        expect(key_learn_masks(&mem, PTRS, &layout, &masks), "button masks are learned from the live table");
        expect(masks.button[BTN_A] == 0x1000, "A mask learned from jump");
        expect(masks.button[BTN_B] == 0x2000, "B mask learned from confirm");
        expect(masks.modifier_flag[BTN_LB] == 0x0002, "LB chord flag follows the learned LB mask");
        expect(pad_mask_buttons(0x1000, &masks) == pad_button_bit(BTN_A), "a pad setting mask decodes to its button");
        expect(pad_mask_buttons(0x4100, &masks) == (uint16_t)(pad_button_bit(BTN_LB) | pad_button_bit(BTN_X)),
               "a chord mask decodes to every button it names");
        expect(pad_mask_buttons(0, &masks) == 0, "an empty mask names no buttons");
        {
            KeyMasks fallback;
            put_u16(fake.bytes, OBJS + 0x50 * KEY_OBJECT_SIZE + 12, 0);
            put_u16(fake.bytes, OBJS + 0x3D * KEY_OBJECT_SIZE + 12, 0);
            expect(key_learn_masks(&mem, PTRS, &layout, &fallback) && fallback.button[BTN_BACK] == 0x0001 &&
                       fallback.button[BTN_START] == 0x0008,
                   "Back and Start keep the client's pad bits when Chat and the game menu are unbound");
            put_u16(fake.bytes, OBJS + 0x3D * KEY_OBJECT_SIZE + 12, 1);
            expect(key_learn_masks(&mem, PTRS, &layout, &fallback) && fallback.button[BTN_START] == 0x0010 &&
                       fallback.button[BTN_DPAD_UP] == 0,
                   "a fallback bit already used by a learned button is left unassigned");
            put_u16(fake.bytes, OBJS + 0x50 * KEY_OBJECT_SIZE + 12, 1);
        }

        put_u32(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 16, 0x4200); /* custom skill 3 RB+X */
        put_u16(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 12, 0x0005);
        for (index = 0; index < KEY_TABLE_LEN; index++) {
            uint32_t object = get_u32(fake.bytes, PTRS + (size_t)index * 4);
            key_read_entry(&mem, object, &layout, &original[index]);
        }
        pad_config_defaults(&cfg);
        cfg.bind[ACT_CUSTOM1].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_LB) | pad_button_bit(BTN_X));
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "bindings write into the key table");
        expect(get_u32(fake.bytes, OBJS + 0x01 * KEY_OBJECT_SIZE + 16) == 0x1000, "jump stays on A");
        expect(get_u32(fake.bytes, OBJS + 0x3C * KEY_OBJECT_SIZE + 16) == 0x1000, "confirm moves to A");
        expect(get_u32(fake.bytes, OBJS + 0x3B * KEY_OBJECT_SIZE + 16) == 0x2000, "cancel moves to B");
        expect(get_u32(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 16) == 0x4000, "custom skill uses the X mask");
        expect((get_u16(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 12) & 0x0002) != 0,
               "custom skill requires the LB modifier");
        expect(get_u32(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 16) == 0x4200,
               "default custom skill 3 stays on the game's entry while the right palette is default");
        pad_bind_parse("X", &cfg.bind[ACT_CUSTOM1]);
        pad_bind_parse("LT", &cfg.bind[ACT_GUARD]);
        pad_bind_parse("RT", &cfg.bind[ACT_ATTRACT]);
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "palette binds write into custom skills");
        expect((get_u32(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 16) & 0x4000) != 0 &&
                   (get_u16(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 12) & 0x0008) != 0 &&
                   (get_u16(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 12) & 0x0002) == 0,
               "custom skill 1 on X is held with the left palette on LT");
        expect((get_u32(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 16) & 0x4000) != 0 &&
                   (get_u16(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 12) & 0x0010) != 0 &&
                   (get_u16(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 12) & 0x0004) == 0,
               "default custom skill 3 keeps X and follows the right palette to RT");
        cfg.palette_chords = 0;
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "palette chords can be turned off");
        expect(get_u32(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 16) == 0x4200 &&
                   get_u16(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 12) == 0x0005,
               "turning palette chords off restores default custom skill 3");
        expect((get_u16(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 12) & 0x0008) == 0,
               "turning palette chords off drops the palette from custom skill 1");
        pad_config_defaults(&cfg);
        cfg.bind[ACT_CUSTOM1].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_LB) | pad_button_bit(BTN_X));
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "palette binds return to default");
        {
            uint32_t object = 0;
            size_t shoot = OBJS + 0x14 * KEY_OBJECT_SIZE;
            size_t marker = OBJS + 0x84 * KEY_OBJECT_SIZE;
            size_t ruin = OBJS + 0x83 * KEY_OBJECT_SIZE;
            expect(pad_action_kb_at(ACT_SHOOT, 1) == 0x84 && pad_action_kb_at(ACT_JOB2, 1) == 0x83,
                   "Will Marker and Ruin Blade share the rows High Scepter uses them for");
            expect(strcmp(pad_voc_action_label(11, ACT_SHOOT), "Will Marker") == 0 &&
                       strcmp(pad_voc_action_label(11, ACT_JOB2), "Ruin Blade") == 0,
                   "High Scepter names its Will Marker and Ruin Blade rows");
            put_u32(fake.bytes, shoot + 16, 0x0800);
            fake.bytes[marker + 5] = 0;
            original[0x14].pad = 0x0800;
            original[0x84].pad = 0;
            pad_config_defaults(&cfg);
            expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original) &&
                       get_u32(fake.bytes, marker + 16) == 0x0800 && get_u32(fake.bytes, shoot + 16) == 0x0800,
                   "an unbound Will Marker follows Shoot's game binding");
            pad_bind_parse("X", &cfg.bind[ACT_SHOOT]);
            pad_bind_parse("Y", &cfg.bind[ACT_JOB2]);
            expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original) &&
                       get_u32(fake.bytes, marker + 16) == 0x4000 && get_u32(fake.bytes, shoot + 16) == 0x4000 &&
                       get_u32(fake.bytes, ruin + 16) == 0x8000,
                   "binding Job action 12 and 5 also binds Will Marker and Ruin Blade");
            fake.bytes[ruin + 5] = 0x07;
            put_u32(fake.bytes, ruin + 16, 0);
            expect(!key_table_entry(&mem, PTRS, &layout, 0x83, &object) && object == 0,
                   "a slot past 130 that is not its own key entry is ignored");
            expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original) && get_u32(fake.bytes, ruin + 16) == 0,
                   "bindings skip a missing Ruin Blade entry");
            put_u32(fake.bytes, PTRS + 0x83 * 4, 0);
            expect(key_table_valid(&mem, PTRS, &layout) && !key_table_entry(&mem, PTRS, &layout, 0x83, &object),
                   "a table without the High Scepter slots still validates");
            put_u32(fake.bytes, PTRS + 0x83 * 4, (uint32_t)ruin);
            fake.bytes[ruin + 5] = 0x83;
            expect(key_table_entry(&mem, PTRS, &layout, 0x84, &object) && object == marker,
                   "Will Marker's key entry is found past the first 130 slots");
            put_u32(fake.bytes, shoot + 16, 0);
            for (index = 0; index < KEY_TABLE_LEN; index++) {
                put_u32(fake.bytes, OBJS + (size_t)index * KEY_OBJECT_SIZE + 16, original[index].pad);
                put_u16(fake.bytes, OBJS + (size_t)index * KEY_OBJECT_SIZE + 12, original[index].flag);
            }
            put_u32(fake.bytes, shoot + 16, 0);
            original[0x14].pad = 0;
        }
        {
            size_t linking = OBJS + 0x19 * KEY_OBJECT_SIZE;
            size_t follow = OBJS + 0x1A * KEY_OBJECT_SIZE;
            ChordTable chords;
            put_u32(fake.bytes, linking + 16, 0x0200);
            put_u32(fake.bytes, follow + 16, 0x0200);
            original[0x19].pad = 0x0200;
            original[0x1A].pad = 0x0200;
            pad_config_defaults(&cfg);
            pad_bind_parse("Y", &cfg.bind[ACT_LINKING_THROW]);
            expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original) &&
                       get_u32(fake.bytes, linking + 16) == 0x8000 && get_u32(fake.bytes, follow + 16) == 0x8000,
                   "Linking Throw's controller follow-up slot follows its binding when both ship on the same buttons");
            chord_table_build(&chords, &cfg, &masks, original);
            expect(chords.chord[0x1A][0] == pad_button_bit(BTN_Y) && chords.group[0x1A] == chords.group[0x19],
                   "the follow-up slot shares Linking Throw's chord");
            pad_config_defaults(&cfg);
            expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original) &&
                       get_u32(fake.bytes, follow + 16) == 0x0200,
                   "the follow-up slot returns to its shipped buttons with Linking Throw");
            put_u32(fake.bytes, follow + 16, 0x2000);
            original[0x1A].pad = 0x2000;
            pad_bind_parse("Y", &cfg.bind[ACT_LINKING_THROW]);
            expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original) &&
                       get_u32(fake.bytes, follow + 16) == 0x2000,
                   "a follow-up slot shipped on its own buttons keeps them");
            put_u32(fake.bytes, linking + 16, 0);
            put_u32(fake.bytes, follow + 16, 0);
            original[0x19].pad = 0;
            original[0x1A].pad = 0;
        }
        pad_config_defaults(&cfg);
        cfg.bind[ACT_CUSTOM1].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_LB) | pad_button_bit(BTN_X));
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "palette binds return to default");
        cfg.bind[ACT_INTERACT].chord[0].buttons = pad_button_bit(BTN_LT);
        g_write_count = 0;
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "grab can be rebound to LT");
        expect(get_u32(fake.bytes, OBJS + 0x02 * KEY_OBJECT_SIZE + 16) == 0x0400, "interact uses the LT mask");
        expect(get_u32(fake.bytes, OBJS + 0x7E * KEY_OBJECT_SIZE + 16) == 0x2000, "interact does not rewrite the grab-item slot");
        expect((get_u16(fake.bytes, OBJS + 0x02 * KEY_OBJECT_SIZE + 12) & 0x0001) != 0, "interact stays enabled on LT");
        expect((get_u16(fake.bytes, OBJS + 0x02 * KEY_OBJECT_SIZE + 12) & 0x0008) == 0,
               "LT alone is the interact button, not a modifier");
        expect(g_write_count >= 3 && g_write_addrs[0] == OBJS + 0x02 * KEY_OBJECT_SIZE + 16 &&
                   g_write_addrs[1] == OBJS + 0x02 * KEY_OBJECT_SIZE + 20 &&
                   g_write_addrs[2] == OBJS + 0x02 * KEY_OBJECT_SIZE + 12,
               "interact writes the LT mask before the valid bit");
        cfg.bind[ACT_INTERACT].chord[0].buttons = PAD_CHORD_DEFAULT;
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "interact can return to the game default");
        expect(get_u32(fake.bytes, OBJS + 0x02 * KEY_OBJECT_SIZE + 16) == 0x2000, "default restores interact to B");
        cfg.bind[ACT_CHAT].chord[0].buttons = 0;
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "chat can be unbound");
        expect(get_u32(fake.bytes, OBJS + 0x39 * KEY_OBJECT_SIZE + 16) == 0, "unbound chat clears the chat slot");
        cfg.bind[ACT_MINIMAP].chord[0].buttons = pad_button_bit(BTN_LT);
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "mini-map can be rebound to LT");
        expect(get_u32(fake.bytes, OBJS + 0x69 * KEY_OBJECT_SIZE + 16) == 0x0400, "mini-map uses the LT mask");
        cfg.bind[ACT_CONFIRM].chord[0].buttons = PAD_CHORD_DEFAULT;
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "confirm can return to the game default");
        expect(get_u32(fake.bytes, OBJS + 0x3C * KEY_OBJECT_SIZE + 16) == 0x2000, "default restores confirm to B");
        cfg.bind[ACT_CONFIRM].chord[0].buttons = pad_button_bit(BTN_A);

        {
            uint32_t setting[PAD_SETTING_COUNT];
            uint32_t original_setting[PAD_SETTING_COUNT];
            memset(setting, 0, sizeof(setting));
            setting[0x1B] = 0x1000;
            setting[0x00] = 0x2000;
            setting[0x01] = 0x1000;
            setting[0x09] = 0x4000;
            setting[0x08] = 0x0100;
            setting[0x02] = 0x0010;
            setting[0x0A] = 0x8000;
            setting[0x20] = 0x2000;
            setting[0x24] = 0x2000;
            memcpy(original_setting, setting, sizeof(setting));
            expect(pad_setting_matches(setting, &masks), "pad setting table matches learned masks");
            cfg.bind[ACT_GRAB].chord[0].buttons = pad_button_bit(BTN_LT);
            cfg.bind[ACT_INTERACT].chord[0].buttons = pad_button_bit(BTN_B);
            pad_setting_apply(setting, &masks, &cfg, original_setting);
            expect(setting[0x1B] == 0x1000, "stage jump stays on A");
            expect(setting[0x00] == 0x1000, "menu confirm moves to A");
            expect(setting[0x01] == 0x2000, "menu cancel moves to B");
            expect(setting[0x20] == 0x2000, "interact prompt stays on B");
            expect(setting[0x24] == 0x0400, "grab prompt moves to LT");
            setting[0x21] = 0x0200;
            setting[0x22] = 0x0100;
            original_setting[0x21] = 0x0200;
            original_setting[0x22] = 0x0100;
            pad_bind_parse("LT", &cfg.bind[ACT_GUARD]);
            pad_bind_parse("None", &cfg.bind[ACT_ATTRACT]);
            pad_setting_apply(setting, &masks, &cfg, original_setting);
            expect(setting[0x22] == 0x0400, "left palette guide follows the left palette to LT");
            expect(setting[0x21] == 0, "unbound right palette clears its guide");
            pad_bind_parse("Default", &cfg.bind[ACT_GUARD]);
            pad_bind_parse("Default", &cfg.bind[ACT_ATTRACT]);
            pad_setting_apply(setting, &masks, &cfg, original_setting);
            expect(setting[0x22] == 0x0100 && setting[0x21] == 0x0200, "default palettes restore their guides");
            cfg.bind[ACT_MENU].chord[0].buttons = pad_button_bit(BTN_BACK);
            pad_setting_apply(setting, &masks, &cfg, original_setting);
            expect(setting[0x02] == 0x0020 && setting[0x37] == 0x0020, "game menu guide follows the menu button");
            pad_bind_parse("Default", &cfg.bind[ACT_MENU]);
        }

        {
            ChordTable chords;
            PadConfig shadow_cfg;
            uint16_t rt_x = (uint16_t)(pad_button_bit(BTN_RT) | pad_button_bit(BTN_X));
            uint16_t rb_x = (uint16_t)(pad_button_bit(BTN_RB) | pad_button_bit(BTN_X));
            pad_config_defaults(&shadow_cfg);
            shadow_cfg.bind[ACT_ELIXIR].chord[0].buttons = rt_x;
            chord_table_build(&chords, &shadow_cfg, &masks, original);
            expect(chord_table_shadowed(&chords, 0x0C, rt_x), "RT+X sets aside the normal attack on X");
            expect(!chord_table_shadowed(&chords, 0x59, rt_x), "RT+X fires the job action bound to it");
            expect(!chord_table_shadowed(&chords, 0x0C, pad_button_bit(BTN_X)), "X alone still attacks");
            expect(chord_table_shadowed(&chords, 0x0C, rb_x), "the right palette chord sets aside the normal attack");
            expect(!chord_table_shadowed(&chords, 0x3E, rt_x), "menu X is not set aside by a field chord");
            expect(!chord_table_shadowed(&chords, 0x38, rt_x), "a trigger-only binding is never set aside");
            expect(!chord_table_shadowed(&chords, 0x0C, (uint16_t)(pad_button_bit(BTN_LT) | pad_button_bit(BTN_X))),
                   "a held modifier with no chord of its own leaves X alone");
            shadow_cfg.bind[ACT_JOB3].chord[0].buttons = pad_button_bit(BTN_B);
            shadow_cfg.bind[ACT_JOB2].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_RB) | pad_button_bit(BTN_B));
            chord_table_build(&chords, &shadow_cfg, &masks, original);
            expect(chord_table_yields_to_touch(&chords, pad_action_kb(ACT_JOB3), pad_button_bit(BTN_B)) &&
                       !chord_table_yields_to_touch(&chords, KEY_TOUCH, pad_button_bit(BTN_B)),
                   "a job action sharing B with Interact gives way while a prompt is up");
            expect(!chord_table_yields_to_touch(&chords, pad_action_kb(ACT_JOB2),
                                                (uint16_t)(pad_button_bit(BTN_RB) | pad_button_bit(BTN_B))) &&
                       !chord_table_yields_to_touch(&chords, pad_action_kb(ACT_JOB3), pad_button_bit(BTN_X)) &&
                       !chord_table_yields_to_touch(&chords, 0x3B, pad_button_bit(BTN_B)),
                   "other chords, other buttons, and menu cancel keep firing");
            expect(!chord_table_yields_to_menu_shortcut(&chords, 0x39, pad_button_bit(BTN_BACK)),
                   "Chat keeps Back while no menu shortcut uses it");
            pad_bind_parse("Back", &shadow_cfg.bind[ACT_OPEN_MAP]);
            chord_table_build(&chords, &shadow_cfg, &masks, original);
            expect(chord_table_yields_to_menu_shortcut(&chords, 0x39, pad_button_bit(BTN_BACK)) &&
                       chord_table_yields_to_menu_shortcut(&chords, 0x50, pad_button_bit(BTN_BACK)),
                   "Chat gives way to a menu shortcut bound to the same button");
            expect(!chord_table_yields_to_menu_shortcut(&chords, 0x36, pad_button_bit(BTN_BACK)) &&
                       !chord_table_yields_to_menu_shortcut(&chords, 0x0C, pad_button_bit(BTN_BACK)) &&
                       !chord_table_yields_to_menu_shortcut(&chords, 0x39, pad_button_bit(BTN_X)),
                   "the menu shortcut itself and other actions keep firing");
            pad_bind_parse("None", &shadow_cfg.bind[ACT_OPEN_MAP]);
            shadow_cfg.enabled = 0;
            chord_table_build(&chords, &shadow_cfg, &masks, original);
            expect(!chord_table_shadowed(&chords, 0x0C, rt_x), "nothing is set aside while bindings are off");
        }

        {
            PadState now;
            PadState before;
            PadBind grab;
            memset(&now, 0, sizeof(now));
            memset(&before, 0, sizeof(before));
            pad_bind_parse("LT", &grab);
            now.lt = 200;
            expect(pad_bind_query(&grab, PAD_GET_TRG, &now, &before, 30), "grab trigger fires when LT goes down");
            before = now;
            expect(!pad_bind_query(&grab, PAD_GET_TRG, &now, &before, 30), "held LT is not a new grab trigger");
            expect(pad_bind_query(&grab, PAD_GET_ON, &now, &before, 30), "held LT keeps grab held");
        }

        free(fake.bytes);
    }

    test_option_signatures();
    test_x86stub();
    test_menutable();
    test_vocations();
    test_action_hud();
    test_key_config_signatures();

    if (g_fails) {
        fprintf(stderr, "%d checks failed\n", g_fails);
        return 1;
    }
    printf("all padbind checks passed\n");
    return 0;
}
