#include "padimports.h"

static HMODULE g_self;

__declspec(dllexport) void InitializeASI(void) {
    pad_imports_install(g_self);
}

static DWORD WINAPI boot_asi(LPVOID param) {
    (void)param;
    pad_imports_install(g_self);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = instance;
        DisableThreadLibraryCalls(instance);
        CreateThread(NULL, 0, boot_asi, NULL, 0, NULL);
    }
    return TRUE;
}
