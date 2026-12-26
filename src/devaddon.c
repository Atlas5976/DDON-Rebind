#include "padimports.h"
#include "runtime.h"

#include <windows.h>
#include <stdio.h>

/* Development build of the full edition. The launcher rewrites version.dll on
 * every start, so version.dll loads this file from its own folder when it is
 * there and hands over its module, which keeps the ini and log beside it. */
__declspec(dllexport) int DDOPadBind_Start(HMODULE host) {
    char self[MAX_PATH];
    char line[MAX_PATH + 64];
    pad_imports_install(host);
    if (GetModuleFileNameA(GetModuleHandleA("DDOPadBind-dev.dll"), self, MAX_PATH)) {
        snprintf(line, sizeof(line), "development build running from %s", self);
        pad_runtime_log(line);
    }
    return 1;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}
