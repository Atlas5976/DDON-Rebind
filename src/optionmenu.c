#include "optionmenu.h"

#include "codesig.h"
#include "gamehook.h"
#include "ingamemenu.h"
#include "menutable.h"
#include "x86stub.h"

#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define BUTTON_CONFIG_ROW 0x5000u
#define INPUT_CATEGORY 206u
#define INPUT_TAB 206u
#define PAD_CAPTION 211u
#define CALIBRATION_ROW 214u
#define OBJECT_GET_DTI_SLOT 4
#define DTI_NEW_INSTANCE_SLOT 1
#define DTI_ALLOC_TAG 0x1Cu
#define ALLOCATOR_ALLOC_SLOT 8
#define ALLOCATOR_FREE_SLOT 13
#define ARRAY_ALIGN 0x10u
#define STUB_BYTES 512

/* MtArray destructor tail: frees the pointer storage through the class
 * allocator, which names the descriptor and allocator lookup we reuse. */
#define SIG_ARRAY_FREE "68 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B 10 83 C4 04 FF 76 10 8B C8 FF 52 34"
#define ARRAY_DTOR_SCAN 0x60u

typedef uint32_t(__fastcall *ThisFn)(uint32_t self, uint32_t unused);
typedef uint32_t(__cdecl *GetAllocatorFn)(uint32_t dti);
typedef uint32_t(__fastcall *AllocFn)(uint32_t self, uint32_t unused, uint32_t size, uint32_t align, uint32_t tag);
typedef void(__fastcall *FreeFn)(uint32_t self, uint32_t unused, uint32_t ptr);

typedef struct ArrayAllocator {
    uint32_t dti;
    GetAllocatorFn get_allocator;
} ArrayAllocator;

static void (*g_log)(const char *line);
static int g_installed;
static uint8_t *g_stubs;
static size_t g_stub_used;
static uintptr_t g_load_site;
static uintptr_t g_label_site;
static uintptr_t g_press_site;
static uint32_t g_message_slot;
static uint32_t g_label_other;
static uint32_t g_label_customize;
static uint8_t g_press_disp;
static uint32_t g_press_skip;
static volatile uint32_t g_option_message;
static uintptr_t g_message_site;
static uint32_t g_message_stub;
static MenuRowResult g_last_result = (MenuRowResult)-1;
static const char g_row_text[] = "Button Config";

static void log_text(const char *text) {
    if (g_log) {
        g_log(text);
    }
}

static int readable(uintptr_t addr, size_t size) {
    MEMORY_BASIC_INFORMATION info;
    uintptr_t end = addr + size;
    if (!addr || end < addr) {
        return 0;
    }
    while (addr < end) {
        DWORD protect;
        if (!VirtualQuery((void *)addr, &info, sizeof(info)) || info.State != MEM_COMMIT) {
            return 0;
        }
        protect = info.Protect & 0xFF;
        if ((info.Protect & PAGE_GUARD) || protect == PAGE_NOACCESS || protect == PAGE_EXECUTE) {
            return 0;
        }
        addr = (uintptr_t)info.BaseAddress + info.RegionSize;
    }
    return 1;
}

static int mem_read32(void *ctx, uint32_t addr, uint32_t *value) {
    (void)ctx;
    if (!readable(addr, 4)) {
        return 0;
    }
    memcpy(value, (const void *)(uintptr_t)addr, 4);
    return 1;
}

static int mem_write32(void *ctx, uint32_t addr, uint32_t value) {
    (void)ctx;
    if (!readable(addr, 4)) {
        return 0;
    }
    memcpy((void *)(uintptr_t)addr, &value, 4);
    return 1;
}

static uint32_t read_u32(uint32_t addr) {
    uint32_t value = 0;
    mem_read32(NULL, addr, &value);
    return value;
}

static int code_pointer(uint32_t addr) {
    MEMORY_BASIC_INFORMATION info;
    DWORD protect;
    if (!addr || !VirtualQuery((void *)(uintptr_t)addr, &info, sizeof(info)) || info.State != MEM_COMMIT) {
        return 0;
    }
    protect = info.Protect & 0xFF;
    return protect == PAGE_EXECUTE || protect == PAGE_EXECUTE_READ || protect == PAGE_EXECUTE_READWRITE ||
           protect == PAGE_EXECUTE_WRITECOPY;
}

static uint32_t new_row(void *ctx, uint32_t template_row) {
    uint32_t vtable = read_u32(template_row);
    uint32_t get_dti = vtable ? read_u32(vtable + OBJECT_GET_DTI_SLOT * 4) : 0;
    uint32_t dti;
    uint32_t factory;
    uint32_t row;
    (void)ctx;
    if (!code_pointer(get_dti)) {
        return 0;
    }
    dti = ((ThisFn)(uintptr_t)get_dti)(template_row, 0);
    factory = dti ? read_u32(read_u32(dti) + DTI_NEW_INSTANCE_SLOT * 4) : 0;
    if (!code_pointer(factory)) {
        return 0;
    }
    row = ((ThisFn)(uintptr_t)factory)(dti, 0);
    if (row && read_u32(row) != vtable) {
        log_text("button config row: the row factory built a different class, leaving the table alone");
        return 0;
    }
    return row;
}

static int find_array_allocator(uint32_t array, ArrayAllocator *out) {
    uint32_t dtor = read_u32(read_u32(array));
    long at;
    if (!code_pointer(dtor) || !readable(dtor, ARRAY_DTOR_SCAN)) {
        return 0;
    }
    at = code_find((const uint8_t *)(uintptr_t)dtor, ARRAY_DTOR_SCAN, SIG_ARRAY_FREE, 0);
    if (at < 0) {
        return 0;
    }
    out->dti = read_u32(dtor + (uint32_t)at + 1);
    out->get_allocator = (GetAllocatorFn)(uintptr_t)x86_rel_target((const uint8_t *)(uintptr_t)(dtor + at + 6),
                                                                   dtor + (uint32_t)at + 6);
    return out->dti && code_pointer((uint32_t)(uintptr_t)out->get_allocator);
}

static uint32_t allocator_method(const ArrayAllocator *array, int slot, uint32_t *allocator) {
    *allocator = array->get_allocator(array->dti);
    return *allocator ? read_u32(read_u32(*allocator) + (uint32_t)slot * 4) : 0;
}

static uint32_t alloc_items(void *ctx, uint32_t bytes) {
    const ArrayAllocator *array = ctx;
    uint32_t allocator;
    uint32_t method = allocator_method(array, ALLOCATOR_ALLOC_SLOT, &allocator);
    if (!code_pointer(method)) {
        return 0;
    }
    return ((AllocFn)(uintptr_t)method)(allocator, 0, bytes, ARRAY_ALIGN, read_u32(array->dti + DTI_ALLOC_TAG));
}

static void free_items(void *ctx, uint32_t items) {
    const ArrayAllocator *array = ctx;
    uint32_t allocator;
    uint32_t method = allocator_method(array, ALLOCATOR_FREE_SLOT, &allocator);
    if (code_pointer(method)) {
        ((FreeFn)(uintptr_t)method)(allocator, 0, items);
    }
}

static uint8_t *stub_space(size_t bytes) {
    uint8_t *at;
    if (!g_stubs) {
        g_stubs = VirtualAlloc(NULL, STUB_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!g_stubs) {
            return NULL;
        }
    }
    if (bytes > STUB_BYTES - g_stub_used) {
        return NULL;
    }
    at = g_stubs + g_stub_used;
    g_stub_used += (bytes + 15) & ~(size_t)15;
    return at;
}

static int finish_stub(X86Stub *stub) {
    if (stub->failed) {
        return 0;
    }
    FlushInstructionCache(GetCurrentProcess(), stub->code, stub->len);
    return 1;
}

static int patch_site(uintptr_t site, size_t length, uint32_t target) {
    DWORD old_protect;
    if (!VirtualProtect((void *)site, length, PAGE_EXECUTE_READWRITE, &old_protect)) {
        return 0;
    }
    x86_patch_jmp((uint8_t *)site, (uint32_t)site, length, target);
    VirtualProtect((void *)site, length, old_protect, &old_protect);
    FlushInstructionCache(GetCurrentProcess(), (void *)site, length);
    return 1;
}

/* Revival rewrites the lookup's prologue at startup, so this chains to
 * whatever jump is there the first time the option window loads. */
static void hook_message_lookup(void) {
    static const uint8_t check_row[] = {0x81, 0x7C, 0x24, 0x08};
    static const uint8_t load_file[] = {0x8B, 0x44, 0x24, 0x04, 0x3B, 0x05};
    static const uint8_t ret8[] = {0xC2, 0x08, 0x00};
    uint32_t previous;
    uint8_t mov_eax = 0xB8;
    uint8_t *code;
    X86Stub stub;
    size_t to_chain;
    size_t to_chain2;
    if (g_message_stub) {
        return;
    }
    if (gamehook_find_code(SIG_GUI_MESSAGE, NULL, NULL, &g_message_site) != 1) {
        log_text("button config: message lookup not found, the row will show the game's fallback text");
        g_message_stub = 1;
        return;
    }
    previous = x86_rel_target((const uint8_t *)(g_message_site + 1), (uint32_t)g_message_site + 1);
    code = stub_space(64);
    if (!code) {
        g_message_stub = 1;
        return;
    }
    x86_init(&stub, code, 64, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, check_row, sizeof(check_row));
    x86_u32(&stub, BUTTON_CONFIG_ROW);
    to_chain = x86_jcc_forward(&stub, X86_JNE);
    x86_bytes(&stub, load_file, sizeof(load_file));
    x86_u32(&stub, (uint32_t)(uintptr_t)&g_option_message);
    to_chain2 = x86_jcc_forward(&stub, X86_JNE);
    x86_bytes(&stub, &mov_eax, 1);
    x86_u32(&stub, (uint32_t)(uintptr_t)g_row_text);
    x86_bytes(&stub, ret8, sizeof(ret8));
    x86_bind(&stub, to_chain);
    x86_bind(&stub, to_chain2);
    x86_jmp(&stub, previous);
    g_message_stub = (uint32_t)(uintptr_t)code;
    if (!finish_stub(&stub) || !patch_site(g_message_site, SIG_GUI_MESSAGE_HOOK_LEN, g_message_stub)) {
        log_text("button config: could not hook the message lookup");
        return;
    }
    log_text("button config: message lookup chained");
}

static void __cdecl on_option_loaded(uint32_t gui) {
    MenuRowSpec spec = {INPUT_CATEGORY, INPUT_TAB, PAD_CAPTION, CALIBRATION_ROW, BUTTON_CONFIG_ROW, MENU_CTRL_BUTTON};
    ArrayAllocator array;
    MenuOps ops = {&array, mem_read32, mem_write32, new_row, alloc_items, free_items};
    uint32_t table = read_u32(gui + g_message_slot - 4);
    uint32_t rows;
    MenuRowResult result;
    g_option_message = read_u32(gui + g_message_slot);
    hook_message_lookup();
    rows = menu_find_rows(&ops, table, &spec);
    if (!rows) {
        result = MENU_ROW_NO_CAPTION;
    } else if (!find_array_allocator(rows, &array)) {
        result = MENU_ROW_FAILED;
    } else {
        result = menu_add_row(&ops, table, &spec);
    }
    if (result != g_last_result) {
        char line[128];
        snprintf(line, sizeof(line), "button config row: %s (table=%08lX)", menu_row_result_name(result),
                 (unsigned long)table);
        log_text(line);
        g_last_result = result;
    }
}

static void __cdecl on_button_config(void) {
    log_text("button config: opening the controller actions menu");
    ingamemenu_request_open();
}

static int build_load_stub(void) {
    static const uint8_t prologue[] = {0x83, 0xC4, 0x0C, 0x60, 0x56};
    static const uint8_t epilogue[] = {0x83, 0xC4, 0x04, 0x61, 0x84, 0xC0};
    uint8_t *code = stub_space(48);
    X86Stub stub;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 48, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, prologue, sizeof(prologue));
    x86_call(&stub, (uint32_t)(uintptr_t)on_option_loaded);
    x86_bytes(&stub, epilogue, sizeof(epilogue));
    x86_jmp(&stub, (uint32_t)(g_load_site + SIG_OPTION_LOAD_HOOK_LEN));
    return finish_stub(&stub) && patch_site(g_load_site, SIG_OPTION_LOAD_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

static int build_label_stub(void) {
    static const uint8_t sub_eax_c[] = {0x83, 0xE8, 0x0C};
    static const uint8_t cmp_ebx[] = {0x81, 0xFB};
    uint8_t dec_eax = 0x48;
    uint8_t mov_ebx = 0xBB;
    uint32_t back = (uint32_t)(g_label_site + SIG_OPTION_LABEL_HOOK_LEN);
    uint8_t *code = stub_space(64);
    X86Stub stub;
    size_t to_customize;
    size_t to_customize2;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 64, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, cmp_ebx, sizeof(cmp_ebx));
    x86_u32(&stub, BUTTON_CONFIG_ROW);
    to_customize = x86_jcc_forward(&stub, X86_JE);
    x86_bytes(&stub, sub_eax_c, sizeof(sub_eax_c));
    to_customize2 = x86_jcc_forward(&stub, X86_JE);
    x86_bytes(&stub, &dec_eax, 1);
    x86_jcc(&stub, X86_JNE, back);
    x86_bytes(&stub, &mov_ebx, 1);
    x86_u32(&stub, g_label_other);
    x86_jmp(&stub, back);
    x86_bind(&stub, to_customize);
    x86_bind(&stub, to_customize2);
    x86_bytes(&stub, &mov_ebx, 1);
    x86_u32(&stub, g_label_customize);
    x86_jmp(&stub, back);
    return finish_stub(&stub) && patch_site(g_label_site, SIG_OPTION_LABEL_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

static int build_press_stub(void) {
    static const uint8_t sub_eax_2[] = {0x83, 0xE8, 0x02};
    static const uint8_t cmp_row[] = {0x81, 0x38};
    uint8_t load_slot[] = {0x8B, 0x44, 0x24, g_press_disp};
    uint8_t pushad = 0x60;
    uint8_t popad = 0x61;
    uint8_t *code = stub_space(64);
    X86Stub stub;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 64, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, sub_eax_2, sizeof(sub_eax_2));
    x86_jcc(&stub, X86_JE, (uint32_t)(g_press_site + SIG_OPTION_PRESS_HOOK_LEN));
    x86_bytes(&stub, load_slot, sizeof(load_slot));
    x86_bytes(&stub, cmp_row, sizeof(cmp_row));
    x86_u32(&stub, BUTTON_CONFIG_ROW);
    x86_jcc(&stub, X86_JNE, g_press_skip);
    x86_bytes(&stub, &pushad, 1);
    x86_call(&stub, (uint32_t)(uintptr_t)on_button_config);
    x86_bytes(&stub, &popad, 1);
    x86_jmp(&stub, g_press_skip);
    return finish_stub(&stub) && patch_site(g_press_site, SIG_OPTION_PRESS_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

static int loads_option_messages(uintptr_t hit, void *ctx) {
    uint32_t path = read_u32((uint32_t)(hit + SIG_OPTION_LOAD_PATH));
    (void)ctx;
    return readable(path, sizeof(OPTION_MESSAGE_PATH)) &&
           memcmp((const void *)(uintptr_t)path, OPTION_MESSAGE_PATH, sizeof(OPTION_MESSAGE_PATH)) == 0;
}

static int find_load_site(int *matches) {
    uintptr_t hit = 0;
    *matches = gamehook_find_code(SIG_OPTION_LOAD, loads_option_messages, NULL, &hit);
    if (*matches != 1) {
        return 0;
    }
    g_load_site = hit + SIG_OPTION_LOAD_HOOK;
    g_message_slot = read_u32((uint32_t)(hit + SIG_OPTION_LOAD_MESSAGE_SLOT));
    return g_message_slot >= 4;
}

void optionmenu_install(void (*log)(const char *line)) {
    uintptr_t hit;
    int matches;
    char line[192];
    g_log = log;
    if (g_installed) {
        return;
    }
    g_installed = 1;
    if (!find_load_site(&matches)) {
        snprintf(line, sizeof(line),
                 "button config: option window setup not found (option matches=%d), the Input tab stays as the game "
                 "builds it",
                 matches);
        log_text(line);
        return;
    }
    if (gamehook_find_code(SIG_OPTION_LABEL, NULL, NULL, &hit) != 1) {
        log_text("button config: option button caption code not found, the Input tab stays as the game builds it");
        return;
    }
    g_label_site = hit + SIG_OPTION_LABEL_HOOK;
    g_label_other = read_u32((uint32_t)(hit + SIG_OPTION_LABEL_OTHER));
    g_label_customize = read_u32((uint32_t)(hit + SIG_OPTION_LABEL_CUSTOMIZE));
    if (gamehook_find_code(SIG_OPTION_PRESS, NULL, NULL, &hit) != 1) {
        log_text("button config: option button press code not found, the Input tab stays as the game builds it");
        return;
    }
    g_press_site = hit + SIG_OPTION_PRESS_HOOK;
    g_press_disp = *(const uint8_t *)(hit + SIG_OPTION_PRESS_SLOT_DISP);
    g_press_skip = x86_rel_target((const uint8_t *)(hit + SIG_OPTION_PRESS_SKIP_REL),
                                  (uint32_t)(hit + SIG_OPTION_PRESS_SKIP_REL));
    if (!build_label_stub() || !build_press_stub() || !build_load_stub()) {
        log_text("button config: could not patch the option window");
        return;
    }
    snprintf(line, sizeof(line),
             "button config: option window hooked (setup=%08lX caption=%08lX press=%08lX message slot=%lX)",
             (unsigned long)g_load_site, (unsigned long)g_label_site, (unsigned long)g_press_site,
             (unsigned long)g_message_slot);
    log_text(line);
}
