#include "padimports.h"

#include <windows.h>

/* Revival ships a version.dll beside DDO.exe that forwards to the system
 * version.dll and loads revival.dll from the game folder. The launcher only
 * lets mods replace files the client already has, so the full edition takes
 * this file's place and keeps doing both jobs before starting the addon. */

#define VERSION_EXPORTS 17

void *g_version_exports[VERSION_EXPORTS];

static const char *const g_version_names[VERSION_EXPORTS] = {
    "GetFileVersionInfoA",     "GetFileVersionInfoByHandle", "GetFileVersionInfoExA",   "GetFileVersionInfoExW",
    "GetFileVersionInfoSizeA", "GetFileVersionInfoSizeExA",  "GetFileVersionInfoSizeExW", "GetFileVersionInfoSizeW",
    "GetFileVersionInfoW",     "VerFindFileA",               "VerFindFileW",            "VerInstallFileA",
    "VerInstallFileW",         "VerLanguageNameA",           "VerLanguageNameW",        "VerQueryValueA",
    "VerQueryValueW"};

#define VERSION_STUB(index, name)                                                                                      \
    __asm__(".text\n.globl _pb_" #name "\n_pb_" #name ":\n\tjmp *_g_version_exports+" #index "*4\n");

VERSION_STUB(0, GetFileVersionInfoA)
VERSION_STUB(1, GetFileVersionInfoByHandle)
VERSION_STUB(2, GetFileVersionInfoExA)
VERSION_STUB(3, GetFileVersionInfoExW)
VERSION_STUB(4, GetFileVersionInfoSizeA)
VERSION_STUB(5, GetFileVersionInfoSizeExA)
VERSION_STUB(6, GetFileVersionInfoSizeExW)
VERSION_STUB(7, GetFileVersionInfoSizeW)
VERSION_STUB(8, GetFileVersionInfoW)
VERSION_STUB(9, VerFindFileA)
VERSION_STUB(10, VerFindFileW)
VERSION_STUB(11, VerInstallFileA)
VERSION_STUB(12, VerInstallFileW)
VERSION_STUB(13, VerLanguageNameA)
VERSION_STUB(14, VerLanguageNameW)
VERSION_STUB(15, VerQueryValueA)
VERSION_STUB(16, VerQueryValueW)

static HMODULE g_self;

static void load_system_version(void) {
    char path[MAX_PATH + 16];
    HMODULE system;
    int i;
    UINT len = GetSystemDirectoryA(path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return;
    }
    lstrcatA(path, "\\version.dll");
    system = LoadLibraryA(path);
    if (!system) {
        return;
    }
    for (i = 0; i < VERSION_EXPORTS; i++) {
        g_version_exports[i] = (void *)GetProcAddress(system, g_version_names[i]);
    }
}

static void load_revival(void) {
    char path[MAX_PATH + 16];
    char *slash = NULL;
    char *at;
    DWORD len = GetModuleFileNameA(NULL, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return;
    }
    for (at = path; *at; at++) {
        if (*at == '\\' || *at == '/') {
            slash = at;
        }
    }
    if (slash) {
        slash[1] = 0;
    } else {
        path[0] = 0;
    }
    lstrcatA(path, "revival.dll");
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
        LoadLibraryA(path);
    }
}

typedef int(__cdecl *DevStartFn)(HMODULE host);

/* A DDOPadBind-dev.dll beside this file takes over from the built-in addon,
 * so a development build can be linked in without rebuilding the mod. */
static int start_dev_build(void) {
    char path[MAX_PATH + 32];
    char *slash = NULL;
    char *at;
    HMODULE dev;
    DevStartFn start;
    DWORD len = GetModuleFileNameA(g_self, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return 0;
    }
    for (at = path; *at; at++) {
        if (*at == '\\' || *at == '/') {
            slash = at;
        }
    }
    if (slash) {
        slash[1] = 0;
    } else {
        path[0] = 0;
    }
    lstrcatA(path, "DDOPadBind-dev.dll");
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
        return 0;
    }
    dev = LoadLibraryA(path);
    start = dev ? (DevStartFn)(void *)GetProcAddress(dev, "DDOPadBind_Start") : NULL;
    return start && start(g_self);
}

static DWORD WINAPI boot_addon(LPVOID param) {
    (void)param;
    if (!start_dev_build()) {
        pad_imports_install(g_self);
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = instance;
        DisableThreadLibraryCalls(instance);
        load_system_version();
        load_revival();
        CreateThread(NULL, 0, boot_addon, NULL, 0, NULL);
    }
    return TRUE;
}
