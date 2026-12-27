// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The tables of functions that a program gives for code it made: a large one, in order and not, and unwind information that never
// ends, which only the thread that asks may suffer from.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

enum { COUNT = 20000 };
static int failures;
static void check(int good, const char *what, int n) { if (!good && failures++ < 20) printf("tables.c: %s, %d\n", what, n); }
static double now(void) { LARGE_INTEGER a, f; QueryPerformanceCounter(&a); QueryPerformanceFrequency(&f); return a.QuadPart * 1e6 / f.QuadPart; }
static LONG CALLBACK refused(EXCEPTION_POINTERS *e) { (void)e; ExitThread(7); }

// An entry whose unwind information goes on in the entry itself.
static DWORD WINAPI unwind(void *at) {
    unsigned char *code = at; RUNTIME_FUNCTION *f = (void *)(code + 0x100);
    f->BeginAddress = 0; f->EndAddress = 0x40; f->UnwindData = 0x200;
    unsigned char *info = code + 0x200;
    info[0] = 1 | 4 << 3; info[1] = info[2] = info[3] = 0;
    *(RUNTIME_FUNCTION *)(info + 4) = *f;
    memset(code, 0x90, 0x40);
    CONTEXT c; void *data; ULONG64 frame;
    RtlCaptureContext(&c);
    RtlVirtualUnwind(UNW_FLAG_EHANDLER, (ULONG64)code, (ULONG64)code + 8, f, &c, &data, &frame, NULL);
    return 8;
}

int main(void) {
    char *code = VirtualAlloc(NULL, 0x200000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    RUNTIME_FUNCTION *t = calloc(COUNT, sizeof *t); ULONG64 base;
    for (int i = 0; i < COUNT; i++) { t[i].BeginAddress = i * 64; t[i].EndAddress = i * 64 + 60; t[i].UnwindData = 0x1F0000; }
    check(RtlAddFunctionTable(t, COUNT, (ULONG64)code), "RtlAddFunctionTable", 0);
    for (int i = 0; i < COUNT; i += 61) for (int k = 0; k < 64; k += 9)
        check(RtlLookupFunctionEntry((ULONG64)code + 64 * i + k, &base, NULL) == (k < 60 ? t + i : NULL) && (k >= 60 || base == (ULONG64)code), "the entry of an address", i);
    double best = 1e30;
    for (int k = 0; k < 5; k++) { double s = now(); for (int i = 0; i < 200; i++) RtlLookupFunctionEntry((ULONG64)code + 64 * (COUNT - 1) + 5, &base, NULL); s = (now() - s) / 200; if (s < best) best = s; }
    printf("the last of %d entries: %.2f us\n", COUNT, best);
    // The same entries in another order, which the page doesn't rule out.
    for (int i = 0; i < COUNT; i++) { int j = i * 7919 % COUNT; t[i].BeginAddress = j * 64; t[i].EndAddress = j * 64 + 60; }
    for (int i = 0; i < COUNT; i += 61) { RUNTIME_FUNCTION *f = RtlLookupFunctionEntry((ULONG64)code + t[i].BeginAddress + 9, &base, NULL); check(f == t + i, "the entry in a table without order", i); }
    check(RtlDeleteFunctionTable(t) && !RtlLookupFunctionEntry((ULONG64)code + 5, &base, NULL), "RtlDeleteFunctionTable", 0);
    AddVectoredExceptionHandler(1, refused);
    HANDLE h = CreateThread(NULL, 0, unwind, code, 0, NULL); DWORD ended = 0;
    check(WaitForSingleObject(h, 10000) == WAIT_OBJECT_0 && GetExitCodeThread(h, &ended) && ended == 7, "unwind information without an end", (int)ended);
    printf("tables: %d failed\n", failures);
    return failures != 0;
}
