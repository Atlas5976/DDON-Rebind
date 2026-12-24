#include "runtime.h"

typedef DWORD(WINAPI *GetStateFn)(DWORD, XINPUT_STATE *);
typedef DWORD(WINAPI *KeystrokeFn)(DWORD, DWORD, XINPUT_KEYSTROKE *);

static HMODULE g_self;
static GetStateFn g_get_state;
static GetStateFn g_get_state_ex;
static KeystrokeFn g_keystroke;
static volatile LONG g_hooked;

static DWORD WINAPI hook_get_state(DWORD index, XINPUT_STATE *state) {
    DWORD result = g_get_state ? g_get_state(index, state) : ERROR_DEVICE_NOT_CONNECTED;
    if (result == ERROR_SUCCESS && state) {
        pad_runtime_apply_state(state);
    }
    return result;
}

static DWORD WINAPI hook_get_state_ex(DWORD index, XINPUT_STATE *state) {
    GetStateFn fn = g_get_state_ex ? g_get_state_ex : g_get_state;
    DWORD result = fn ? fn(index, state) : ERROR_DEVICE_NOT_CONNECTED;
    if (result == ERROR_SUCCESS && state) {
        pad_runtime_apply_state(state);
    }
    return result;
}

static DWORD WINAPI hook_keystroke(DWORD index, DWORD reserved, XINPUT_KEYSTROKE *keystroke) {
    DWORD result;
    if (!g_keystroke) {
        return ERROR_DEVICE_NOT_CONNECTED;
    }
    for (;;) {
        result = g_keystroke(index, reserved, keystroke);
        if (result != ERROR_SUCCESS || !keystroke) {
            return result;
        }
        if (pad_runtime_apply_keystroke(keystroke)) {
            return result;
        }
    }
}

static int patch_iat(HMODULE module, const char *dll_name, const char *func_name, void *replacement, void **original) {
    unsigned char *base = (unsigned char *)module;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt;
    IMAGE_IMPORT_DESCRIPTOR *imports;
    DWORD import_rva;

    if (!module || dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return 0;
    }
    nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return 0;
    }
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
        lookup = imports->OriginalFirstThunk
            ? (IMAGE_THUNK_DATA *)(base + imports->OriginalFirstThunk)
            : thunk;
        for (; lookup->u1.AddressOfData; lookup++, thunk++) {
            FARPROC current;
            DWORD old_protect;
            if (IMAGE_SNAP_BY_ORDINAL(lookup->u1.Ordinal)) {
                continue;
            }
            {
                IMAGE_IMPORT_BY_NAME *import_name = (IMAGE_IMPORT_BY_NAME *)(base + lookup->u1.AddressOfData);
                if (lstrcmpA((char *)import_name->Name, func_name) != 0) {
                    continue;
                }
            }
            current = (FARPROC)thunk->u1.Function;
            if (original && !*original) {
                *original = (void *)current;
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

static void hook_ordinal_import(HMODULE module, const char *dll_name, WORD ordinal, void *replacement, void **original) {
    unsigned char *base = (unsigned char *)module;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt;
    IMAGE_IMPORT_DESCRIPTOR *imports;
    DWORD import_rva;

    if (!module || dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return;
    }
    nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    import_rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!import_rva) {
        return;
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
        lookup = imports->OriginalFirstThunk
            ? (IMAGE_THUNK_DATA *)(base + imports->OriginalFirstThunk)
            : thunk;
        for (; lookup->u1.AddressOfData; lookup++, thunk++) {
            DWORD old_protect;
            if (!IMAGE_SNAP_BY_ORDINAL(lookup->u1.Ordinal)) {
                continue;
            }
            if (IMAGE_ORDINAL(lookup->u1.Ordinal) != ordinal) {
                continue;
            }
            if (original && !*original) {
                *original = (void *)thunk->u1.Function;
            }
            if (VirtualProtect(&thunk->u1.Function, sizeof(void *), PAGE_READWRITE, &old_protect)) {
                thunk->u1.Function = (ULONG_PTR)replacement;
                VirtualProtect(&thunk->u1.Function, sizeof(void *), old_protect, &old_protect);
            }
            return;
        }
    }
}

static void install_hooks(void) {
    HMODULE game = GetModuleHandleA(NULL);
    static const char *dlls[] = {"xinput1_3.dll", "XINPUT1_3.dll", "xinput1_4.dll", "xinput9_1_0.dll"};
    int i;
    if (InterlockedCompareExchange(&g_hooked, 1, 0) != 0) {
        return;
    }
    pad_runtime_init(g_self);
    for (i = 0; i < 4; i++) {
        patch_iat(game, dlls[i], "XInputGetState", (void *)hook_get_state, (void **)&g_get_state);
        patch_iat(game, dlls[i], "XInputGetKeystroke", (void *)hook_keystroke, (void **)&g_keystroke);
        hook_ordinal_import(game, dlls[i], 2, (void *)hook_get_state, (void **)&g_get_state);
        hook_ordinal_import(game, dlls[i], 8, (void *)hook_keystroke, (void **)&g_keystroke);
        hook_ordinal_import(game, dlls[i], 100, (void *)hook_get_state_ex, (void **)&g_get_state_ex);
    }
}

__declspec(dllexport) void InitializeASI(void) {
    install_hooks();
}

static DWORD WINAPI boot_asi(LPVOID param) {
    (void)param;
    install_hooks();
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
