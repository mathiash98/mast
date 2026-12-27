// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// An x86-64 program that loads an ARM64EC DLL (-DDLL) when it has long been running and the Mac's threads have called it, by the bridge of
// tests/bridge: they and new ones call functions of the DLL then, whose DllMain hears of each new thread.
#include <windows.h>
#include <stdio.h>
#ifdef DLL
static LONG runs, threads;
BOOL WINAPI DllMain(HINSTANCE dll, DWORD why, void *more) { (void)dll; (void)more; if (why == DLL_THREAD_ATTACH) InterlockedIncrement(&threads); return TRUE; }
__declspec(dllexport) long long theirs(void *sum, long long n) {
    DWORD *p = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 64);
    if (p && !p[15]) InterlockedIncrement(&runs);
    HeapFree(GetProcessHeap(), 0, p);
    InterlockedExchangeAdd64((LONG64 *)sum, n);
    return n * 2;
}
__declspec(dllexport) long counted(long *new_threads) { *new_threads = threads; return runs; }
#else
typedef long long (*Function)(void *, long long);
__declspec(dllimport) long long CallOnThread(Function, void *);
__declspec(dllimport) long long CallPlain(Function, void *, long long);
__declspec(dllimport) ULONG64 CallLater(Function, void *, HANDLE);
static long long mine(void *sum, long long n) { InterlockedExchangeAdd64((LONG64 *)sum, n); return n * 2; }
static int failed;
static void check(const char *what, Function f, HANDLE done) {
    long long sum = 0, later = 0;
    for (int i = 0; i < 20; i++) if (!CallLater(f, &later, done) || WaitForSingleObject(done, 10000)) { later = -1; break; }
    int fine = later == 20000 && CallOnThread(f, &sum) == 4 * 9900 && sum == 4 * 4950 && CallPlain(f, &sum, 100) == 9900;
    printf("%s: %s\n", what, fine ? "ok" : "WRONG");
    failed += !fine;
}
int main(void) {
    HANDLE done = CreateEventA(NULL, FALSE, FALSE, NULL);
    setvbuf(stdout, NULL, _IONBF, 0);
    check("before", mine, done);
    HMODULE dll = LoadLibraryA("late.dll");
    Function theirs = dll ? (Function)(void *)GetProcAddress(dll, "theirs") : NULL;
    long (*counted)(long *) = dll ? (void *)GetProcAddress(dll, "counted") : NULL, threads = 0;
    if (!theirs || !counted) { printf("no DLL, %lu\n", GetLastError()); return 1; }
    check("the DLL's", theirs, done);
    check("the program's", mine, done);
    long runs = counted(&threads);
    if (runs != 520 || threads < 8) { printf("ran %ld times, heard of %ld threads\n", runs, threads); failed++; }
    return failed;
}
#endif
