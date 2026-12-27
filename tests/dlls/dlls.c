// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// How DLLs come and go: dlls.exe PART. The DLLs are beside it, see run.sh.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "tls.h"
static int failed, checks;
#define CHECK(x) do { checks++; if (!(x)) { failed++; printf("  line %d: %s, error %lu\n", __LINE__, #x, GetLastError()); } } while (0)
typedef int (*PLAIN)(void);

// An export that leads on to another DLL: that one has started and has its thread's variable, and goes with the first.
static void forwarded(void) {
    HMODULE m = LoadLibraryA("near.dll");
    PLAIN f = (PLAIN)GetProcAddress(m, "near_f");
    CHECK(f && f() == 1077);
    CHECK(GetModuleHandleA("far.dll") && f == (PLAIN)GetProcAddress(GetModuleHandleA("far.dll"), "far_f") && f == (PLAIN)GetProcAddress(m, "near_f"));
    CHECK(FreeLibrary(m) && !GetModuleHandleA("near.dll") && !GetModuleHandleA("far.dll"));
    // One in a folder of its own, with the other beside it there.
    m = LoadLibraryA("plug\\apart.dll");
    CHECK(m && (f = (PLAIN)GetProcAddress(m, "apart_f")) && f() == 1077);
    CHECK(FreeLibrary(m) && !GetModuleHandleA("behind.dll"));
}
// A load that fails leaves nothing.
static void failing(void) {
    CHECK(!LoadLibraryA("broken.dll") && GetLastError() == ERROR_MOD_NOT_FOUND);
    CHECK(!GetModuleHandleA("broken.dll") && !GetModuleHandleA("far.dll"));
    HMODULE m = LoadLibraryA("far.dll");
    PLAIN f = (PLAIN)GetProcAddress(m, "far_f");
    CHECK(f && f() == 1077);
    CHECK(!LoadLibraryA("refuses.dll") && GetLastError() == ERROR_DLL_INIT_FAILED);
    CHECK(!GetModuleHandleA("refuses.dll") && !GetModuleHandleA("base.dll"));
}
// A path with a folder that doesn't say from where is looked for beside the program first, wherever the current folder is.
static void beside(void) {
    char home[MAX_PATH], at[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, home);
    CHECK(SetCurrentDirectoryA("C:\\Windows"));
    HMODULE m = LoadLibraryA("plug\\apart");
    CHECK(m && GetModuleFileNameA(m, at, MAX_PATH) && strstr(at, "\\plug\\apart.dll") && LoadLibraryA("plug/apart.dll") == m);
    HMODULE data = LoadLibraryExA("plug\\behind.dll", NULL, LOAD_LIBRARY_AS_DATAFILE);
    CHECK(data && FreeLibrary(data));
    CHECK(!LoadLibraryA("plug\\nowhere.dll") && GetLastError() == ERROR_MOD_NOT_FOUND);
    // And from the current one, if the program has none.
    CHECK(SetCurrentDirectoryA(home) && SetCurrentDirectoryA("current") && (m = LoadLibraryA("inner\\base.dll")) && FreeLibrary(m));
}
// A mod's version.dll beside the program, with the override that such mods ask for: it finds the system's by its whole path.
static void proxy(void) {
    char at[MAX_PATH];
    HMODULE m = LoadLibraryA("version.dll");
    CHECK(m && GetProcAddress(m, "far_f"));
    GetSystemDirectoryA(at, MAX_PATH); strcat(at, "\\version.dll");
    HMODULE system = LoadLibraryA(at);
    CHECK(system && system != m && GetProcAddress(system, "GetFileVersionInfoA") && !GetProcAddress(system, "far_f"));
    // The same without an override, by a name alone and the flag for the system's folder.
    m = LoadLibraryExA("winhttp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    CHECK(m && GetProcAddress(m, "WinHttpOpen"));
    CHECK(!LoadLibraryExA("user.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32) && GetLastError() == ERROR_MOD_NOT_FOUND);
}
// A program that wipes its own header, so that nobody copies it from memory: threads still get their variables, and unwinding its tables.
static DWORD WINAPI reads(void *p) { return *mine(); }
static void wiped(void) {
    char *base = (char *)GetModuleHandleA(NULL);
    DWORD old, code = 0;
    CHECK(VirtualProtect(base, 4096, PAGE_READWRITE, &old));
    memset(base, 0, 1024);
    HANDLE t = CreateThread(NULL, 0, reads, NULL, 0, NULL);
    CHECK(t && WaitForSingleObject(t, 10000) == 0 && GetExitCodeThread(t, &code) && code == 77);
#ifdef _WIN64
    ULONG64 of = 0;
    CHECK(RtlLookupFunctionEntry((ULONG64)(ULONG_PTR)wiped, &of, NULL) && of == (ULONG64)(ULONG_PTR)base);
#endif
}
// The process ends with one that needs another, which goes last.
static void ending(void) { CHECK(LoadLibraryA("user.dll")); }
static const struct { const char *name; void (*run)(void); } parts[] = { { "forwarded", forwarded }, { "failing", failing }, { "beside", beside }, { "proxy", proxy }, { "wiped", wiped }, { "ending", ending } };
int main(int n, char **a) {
    setvbuf(stdout, NULL, _IONBF, 0);
    for (unsigned i = 0; i < sizeof parts / sizeof *parts; i++) if (n > 1 && !strcmp(a[1], parts[i].name)) parts[i].run();
    printf("%s: %d checks, %d failed\n", n > 1 ? a[1] : "?", checks, failed);
    return failed != 0;
}
