#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef DWORD(WINAPI *GetStateFn)(DWORD, void *);
typedef DWORD(WINAPI *SetStateFn)(DWORD, void *);
typedef DWORD(WINAPI *CapsFn)(DWORD, DWORD, void *);

int main(void) {
    char path[MAX_PATH];
    char loaded[MAX_PATH];
    HMODULE dll;
    GetModuleFileNameA(NULL, path, MAX_PATH);
    {
        char *slash = strrchr(path, '\\');
        if (slash) {
            slash[1] = 0;
        }
    }
    lstrcatA(path, "xinput1_3.dll");
    dll = LoadLibraryA(path);
    GetStateFn get_state;
    GetStateFn get_state_ord;
    SetStateFn set_state;
    CapsFn caps;
    unsigned char state[16];
    unsigned char vibration[4] = {0};
    unsigned char capability[20];
    DWORD result;

    if (!dll) {
        printf("LoadLibrary failed %lu\n", GetLastError());
        return 1;
    }
    GetModuleFileNameA(dll, loaded, MAX_PATH);
    printf("loaded %s base=%p\n", loaded, (void *)dll);
    get_state = (GetStateFn)GetProcAddress(dll, "XInputGetState");
    get_state_ord = (GetStateFn)GetProcAddress(dll, (LPCSTR)2);
    set_state = (SetStateFn)GetProcAddress(dll, (LPCSTR)3);
    caps = (CapsFn)GetProcAddress(dll, (LPCSTR)4);
    if (!get_state || get_state != get_state_ord || !set_state || !caps) {
        printf("export mismatch name=%p ordinal2=%p set=%p caps=%p\n",
               (void *)get_state, (void *)get_state_ord, (void *)set_state, (void *)caps);
        return 1;
    }
    printf("XInputGetState ptr=%p\n", (void *)get_state);
    result = get_state(0, state);
    printf("XInputGetState -> %lu\n", result);
    result = set_state(0, vibration);
    printf("XInputSetState -> %lu\n", result);
    result = caps(0, 0, capability);
    printf("XInputGetCapabilities -> %lu\n", result);
    return 0;
}
