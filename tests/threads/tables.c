// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The tables of functions that a program gives for code it made: a large one, in order and not, and unwind information that never
// ends, which only the thread that asks may suffer from. And a function that gives the entries when they are asked for.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static RUNTIME_FUNCTION given;
static ULONG64 region;
static int asked, wrong;
static RUNTIME_FUNCTION *CALLBACK gives(DWORD64 pc, void *context) {
    asked++;
    if (context != &given || pc < region || pc >= region + 0x1000) wrong++;
    return pc - region < 0x100 ? &given : NULL;
}
static RUNTIME_FUNCTION *CALLBACK fails(DWORD64 pc, void *context) { asked++; (void)pc; (void)context; RaiseException(0xE0000001, 0, 0, NULL); return NULL; }
static LONG CALLBACK first(EXCEPTION_POINTERS *e) { return e->ExceptionRecord->ExceptionCode == 0xE0000001 ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH; }
static int handled;
static EXCEPTION_DISPOSITION catches(EXCEPTION_RECORD *r, void *frame, CONTEXT *c, void *d) {
    (void)frame; (void)c; (void)d;
    if (r->ExceptionFlags & 6 || r->ExceptionCode != 0xE0000002) return ExceptionContinueSearch;
    handled++;
    return ExceptionContinueExecution;
}
static void raises(void) { RaiseException(0xE0000002, 0, 0, NULL); }
// Code that the program made calls something that raises, and has a handler, which only the function's entry tells of.
static void by_callback(void) {
    unsigned char *code = VirtualAlloc(NULL, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    ULONG64 base = 1, id = (ULONG64)code | 3;
    region = (ULONG64)code;
    // sub rsp, 40; mov rax, raises; call rax; nop, or it returned into the function's end, which has no handler; add rsp, 40; ret. The handler is reached by a jump at 0x80, as its address has 32 bits.
    unsigned char body[] = { 0x48, 0x83, 0xEC, 40, 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0, 0x90, 0x48, 0x83, 0xC4, 40, 0xC3 };
    void *to = raises; memcpy(body + 6, &to, 8); memcpy(code, body, sizeof body);
    unsigned char jump[] = { 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0 };
    to = catches; memcpy(jump + 2, &to, 8); memcpy(code + 0x80, jump, sizeof jump);
    unsigned char info[] = { 1 | UNW_FLAG_EHANDLER << 3, 4, 1, 0, 4, 4 << 4 | 2, 0, 0, 0x80, 0, 0, 0 };
    memcpy(code + 0x200, info, sizeof info);
    given.BeginAddress = 0; given.EndAddress = sizeof body; given.UnwindData = 0x200;
    check(!RtlInstallFunctionTableCallback((ULONG64)code, (ULONG64)code, 0x1000, gives, &given, NULL), "a number without its low bits", 0);
    check(!RtlLookupFunctionEntry(region + 5, &base, NULL), "an address before there is a function for it", 0);
    check(RtlInstallFunctionTableCallback(id, region, 0x1000, gives, &given, NULL), "RtlInstallFunctionTableCallback", 0);
    check(RtlLookupFunctionEntry(region + 5, &base, NULL) == &given && base == region && asked == 1, "the entry that the function gives", asked);
    check(!RtlLookupFunctionEntry(region + 0x300, &base, NULL) && asked == 2, "an address that it gives none for", asked);
    check(!RtlLookupFunctionEntry(region + sizeof body, &base, NULL) && asked == 3, "an address past the entry that it gives", asked);
    check(!RtlLookupFunctionEntry(region + 0x1000, &base, NULL) && asked == 3, "an address past the range", asked);
    ((void (*)(void))code)();
    check(handled == 1 && asked > 3 && !wrong, "an exception that goes through the code", handled);
    check(RtlDeleteFunctionTable((RUNTIME_FUNCTION *)id) && !RtlDeleteFunctionTable((RUNTIME_FUNCTION *)id), "RtlDeleteFunctionTable by the number", 0);
    asked = 0;
    check(!RtlLookupFunctionEntry(region + 5, &base, NULL) && !asked, "a range that was taken off", asked);
    // One that raises an exception itself.
    void *h = AddVectoredExceptionHandler(1, first);
    check(RtlInstallFunctionTableCallback(id, region, 0x1000, fails, NULL, NULL), "RtlInstallFunctionTableCallback", 1);
    check(!RtlLookupFunctionEntry(region + 5, &base, NULL) && asked == 1, "a function that raises", asked);
    check(!RtlLookupFunctionEntry(region + 5, &base, NULL) && asked == 2, "and is asked again", asked);
    check(RtlDeleteFunctionTable((RUNTIME_FUNCTION *)id), "RtlDeleteFunctionTable by the number", 1);
    RemoveVectoredExceptionHandler(h);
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
    by_callback();
    AddVectoredExceptionHandler(1, refused);
    HANDLE h = CreateThread(NULL, 0, unwind, code, 0, NULL); DWORD ended = 0;
    check(WaitForSingleObject(h, 10000) == WAIT_OBJECT_0 && GetExitCodeThread(h, &ended) && ended == 7, "unwind information without an end", (int)ended);
    printf("tables: %d failed\n", failures);
    return failures != 0;
}
