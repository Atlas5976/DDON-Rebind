#include "codepatch.h"

#include <windows.h>
#include <string.h>

#define STUB_POOL_BYTES 4096

static uint8_t *g_pool;
static size_t g_pool_used;

int code_readable(uintptr_t addr, size_t size) {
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

int code_executable(uint32_t addr) {
    MEMORY_BASIC_INFORMATION info;
    DWORD protect;
    if (!addr || !VirtualQuery((void *)(uintptr_t)addr, &info, sizeof(info)) || info.State != MEM_COMMIT) {
        return 0;
    }
    protect = info.Protect & 0xFF;
    return protect == PAGE_EXECUTE || protect == PAGE_EXECUTE_READ || protect == PAGE_EXECUTE_READWRITE ||
           protect == PAGE_EXECUTE_WRITECOPY;
}

uint32_t code_read_u32(uint32_t addr) {
    uint32_t value = 0;
    if (code_readable(addr, 4)) {
        memcpy(&value, (const void *)(uintptr_t)addr, 4);
    }
    return value;
}

uint8_t *code_stub_space(size_t bytes) {
    uint8_t *at;
    if (!g_pool) {
        g_pool = VirtualAlloc(NULL, STUB_POOL_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!g_pool) {
            return NULL;
        }
    }
    if (bytes > STUB_POOL_BYTES - g_pool_used) {
        return NULL;
    }
    at = g_pool + g_pool_used;
    g_pool_used += (bytes + 15) & ~(size_t)15;
    return at;
}

int code_finish_stub(X86Stub *stub) {
    if (stub->failed) {
        return 0;
    }
    FlushInstructionCache(GetCurrentProcess(), stub->code, stub->len);
    return 1;
}

int code_patch_jmp(uintptr_t site, size_t length, uint32_t target) {
    DWORD old_protect;
    if (!VirtualProtect((void *)site, length, PAGE_EXECUTE_READWRITE, &old_protect)) {
        return 0;
    }
    x86_patch_jmp((uint8_t *)site, (uint32_t)site, length, target);
    VirtualProtect((void *)site, length, old_protect, &old_protect);
    FlushInstructionCache(GetCurrentProcess(), (void *)site, length);
    return 1;
}
