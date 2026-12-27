// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The address space with as many regions as a game's level has: each allocation gets the lowest place that is large enough, and
// finds it at once however many regions are below it.
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <psapi.h>

#define UNIT 0x10000u
#ifdef _WIN64
#define MANY 90000
#else
#define MANY 12000
#endif
static char *at[MANY];
static SIZE_T size[MANY];
static unsigned seed = 7;
static unsigned any(unsigned n) { seed = seed * 1103515245u + 12345u; return (seed >> 8) % n; }
static double now(void) { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return c.QuadPart * 1000.0 / f.QuadPart; }

// The lowest free place at or above `from`, as VirtualQuery has it.
static char *lowest(char *from, SIZE_T want) {
    MEMORY_BASIC_INFORMATION m;
    for (char *p = from; VirtualQuery(p, &m, sizeof m) == sizeof m; p = (char *)m.BaseAddress + m.RegionSize) {
        if (m.State != MEM_FREE) continue;
        char *start = (char *)(((ULONG_PTR)p + UNIT - 1) & ~(ULONG_PTR)(UNIT - 1)), *end = (char *)m.BaseAddress + m.RegionSize;
        if (end > start && (SIZE_T)(end - start) >= want) return start;
    }
    return NULL;
}
static int check(char *got, char *expected, SIZE_T want, const char *when) {
    if (got == expected) return 0;
    printf("%s: %p for %zu KB, and %p was free\n", when, got, (size_t)(want >> 10), expected);
    return 1;
}

// The highest free place between two addresses, or NULL.
static char *highest(char *from, char *to, SIZE_T want) {
    MEMORY_BASIC_INFORMATION m;
    char *best = NULL;
    for (char *p = from; p < to && VirtualQuery(p, &m, sizeof m) == sizeof m; p = (char *)m.BaseAddress + m.RegionSize) {
        if (m.State != MEM_FREE) continue;
        char *start = (char *)(((ULONG_PTR)p + UNIT - 1) & ~(ULONG_PTR)(UNIT - 1)), *end = (char *)m.BaseAddress + m.RegionSize;
        char *place = (char *)((ULONG_PTR)(end - want) & ~(ULONG_PTR)(UNIT - 1));
        if (end - want >= start && place >= start) best = place;
    }
    return best;
}
#define DOWN (MEM_RESERVE | MEM_TOP_DOWN)
static int from_the_top(void) {
    int bad = 0, many = MANY / 4;
    char *end = VirtualAlloc(NULL, UNIT, DOWN, PAGE_READWRITE);
    if (!end) return 1;
    double start = now();
    for (int i = 0; i < many; i++) { size[i] = UNIT; if (!(at[i] = VirtualAlloc(NULL, UNIT, DOWN, PAGE_READWRITE))) return 1; }
    double filled = now();
    if (filled - start > 3000) { printf("too slow from the top: %.0f ms\n", filled - start); bad++; }
    for (int i = 0; i < many; i += 3) { VirtualFree(at[i], 0, MEM_RELEASE); at[i] = NULL; }
    for (int n = 0; n < 60 && bad < 5; n++) {
        for (int k = 0; k < 40; k++) {
            int i = any(many);
            if (at[i]) { VirtualFree(at[i], 0, MEM_RELEASE); at[i] = NULL; }
            else { size[i] = 0x1000 * (1 + any(n % 2 ? 300 : 40)); if (!(at[i] = VirtualAlloc(NULL, size[i], DOWN, PAGE_READWRITE))) return 1; }
        }
        SIZE_T want = 0x1000 * (1 + any(200));
        char *low = end;
        for (int i = 0; i < many; i++) if (at[i] && at[i] < low) low = at[i];
        char *expected = highest(low, end, want), *got = VirtualAlloc(NULL, want, DOWN, PAGE_READWRITE);
        if (expected ? got <= end : got > low && got < end) bad += check(got, expected, want, "from the top");
        VirtualFree(got, 0, MEM_RELEASE);
        char *again = VirtualAlloc(NULL, want, DOWN, PAGE_READWRITE);
        bad += check(again, got, want, "from the top again");
        VirtualFree(again, 0, MEM_RELEASE);
    }
    for (int i = 0; i < many; i++) if (at[i] && !VirtualFree(at[i], 0, MEM_RELEASE)) bad++;
    VirtualFree(end, 0, MEM_RELEASE);
    return bad;
}

static SIZE_T held(void) { PROCESS_MEMORY_COUNTERS m = { sizeof m }; GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m); return m.PagefileUsage; }
static __attribute__((noinline)) int deep(int n) { volatile char b[8192]; __asm__ volatile("" : : "r"(b) : "memory"); b[0] = n; b[8191] = n; return n ? deep(n - 1) + b[0] : b[8191]; }
#define IS(c) do { if (!(c)) { printf("line %d: %s, error %lu\n", __LINE__, #c, GetLastError()); bad++; } } while (0)
// What the calls about memory say, and what they cost of it.
static int kinds(void) {
    int bad = 0;
    DWORD was = 0, unit = 0;
    // A thread's StackLimit goes down with its stack.
    volatile NT_TIB *t = (volatile NT_TIB *)NtCurrentTeb();
    deep(20);
    IS((ULONG_PTR)t->StackLimit <= (ULONG_PTR)&bad - 160 * 1024);
    // A view to be copied gets its own protection back.
    HANDLE m = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, UNIT, NULL);
    char *w = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0), *c = MapViewOfFile(m, FILE_MAP_COPY, 0, 0, 0);
    w[0] = 'A';
    IS(VirtualProtect(c, 4096, PAGE_READONLY, &was) && was == PAGE_WRITECOPY);
    IS(VirtualProtect(c, 4096, PAGE_WRITECOPY, &was) && was == PAGE_READONLY);
    if (!bad) { c[0] = 'B'; IS(c[0] == 'B' && w[0] == 'A'); }
    IS(!VirtualProtect(w, 4096, PAGE_WRITECOPY, &was));
    UnmapViewOfFile(c); UnmapViewOfFile(w); CloseHandle(m);
    // MEM_RESET gives back what the pages hold, but nothing beside the range.
    SIZE_T large = 64 << 20;
    char *p = VirtualAlloc(NULL, large, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    memset(p, 7, large);
    SIZE_T full = held();
    IS(VirtualAlloc(p + 100, large - 200, MEM_RESET, PAGE_NOACCESS) == p);
    IS(held() + (60 << 20) < full);
    IS(p[99] == 7 && p[large - 1] == 7);
    p[UNIT] = 5;
    IS(p[UNIT] == 5);
    IS(!VirtualAlloc(p, large, MEM_RESET_UNDO, PAGE_NOACCESS));
    // Where a region's pages change their kind.
    IS(VirtualProtect(p + 0x123000, 0x1000, PAGE_READONLY, &was) && VirtualFree(p + 0x345000, 0x9000, MEM_DECOMMIT));
    static const struct { SIZE_T at, size; DWORD state, protect; } parts[] = {
        { 0, 0x123000, MEM_COMMIT, PAGE_READWRITE }, { 0x5000, 0x11E000, MEM_COMMIT, PAGE_READWRITE }, { 0x123000, 0x1000, MEM_COMMIT, PAGE_READONLY },
        { 0x124000, 0x221000, MEM_COMMIT, PAGE_READWRITE }, { 0x345000, 0x9000, MEM_RESERVE, 0 }, { 0x34E000, (64 << 20) - 0x34E000, MEM_COMMIT, PAGE_READWRITE } };
    MEMORY_BASIC_INFORMATION q;
    PSAPI_WORKING_SET_EX_INFORMATION e[6];
    for (int i = 0; i < 6; i++) {
        IS(VirtualQuery(p + parts[i].at, &q, sizeof q) == sizeof q && q.BaseAddress == p + parts[i].at && q.RegionSize == parts[i].size && q.State == parts[i].state && q.Protect == parts[i].protect);
        e[i].VirtualAddress = p + parts[i].at;
    }
    IS(QueryWorkingSetEx(GetCurrentProcess(), e, sizeof e));
    for (int i = 0; i < 6; i++) IS(e[i].VirtualAttributes.Valid == (parts[i].state == MEM_COMMIT) && (!e[i].VirtualAttributes.Valid || e[i].VirtualAttributes.Win32Protection == parts[i].protect));
    VirtualFree(p, 0, MEM_RELEASE);
    // To ask which pages were written makes none of the others.
    static void *pages[64];
    ULONG_PTR count = 64;
    p = VirtualAlloc(NULL, large, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
    SIZE_T before = held();
    p[0x5000] = 1; p[0x7FFF] = 2; p[large - 1] = 3;
    IS(GetWriteWatch(WRITE_WATCH_FLAG_RESET, p, large, pages, &count, &unit) == 0 && count == 3 && unit == 4096);
    IS(pages[0] == p + 0x5000 && pages[1] == p + 0x7000 && pages[2] == p + large - 4096);
    IS(held() < before + (8 << 20));
    count = 64;
    IS(GetWriteWatch(0, p, large, pages, &count, &unit) == 0 && count == 0);
    p[0x5000] = 0; p[0x100000] = 1;
    count = 64;
    IS(GetWriteWatch(0, p, large, pages, &count, &unit) == 0 && count == 2 && pages[0] == p + 0x5000 && pages[1] == p + 0x100000);
    IS(ResetWriteWatch(p, large) == 0);
    count = 64;
    IS(GetWriteWatch(0, p, large, pages, &count, &unit) == 0 && count == 0);
    VirtualFree(p, 0, MEM_RELEASE);
    return bad;
}

int main(void) {
    int bad = kinds();
    double start = now();
    for (int i = 0; i < MANY; i++) {
        size[i] = UNIT;
        if (!(at[i] = VirtualAlloc(NULL, UNIT, MEM_RESERVE, PAGE_READWRITE))) { printf("no memory for region %d\n", i); return 1; }
    }
    double filled = now();
    // Holes of one unit all over, which larger sizes don't fit in.
    for (int i = 0; i < MANY; i += 3) { VirtualFree(at[i], 0, MEM_RELEASE); at[i] = NULL; }
    double holes = now();
    for (int i = 0; i < MANY; i += 6) { size[i] = 3 * UNIT - 0x2000; if (!(at[i] = VirtualAlloc(NULL, size[i], MEM_RESERVE, PAGE_READWRITE))) return 2; }
    double larger = now();
    // Whatever goes and comes, the place is the lowest that is large enough.
    for (int n = 0; n < 60 && bad < 5; n++) {
        for (int k = 0; k < 40; k++) {
            int i = any(MANY);
            if (at[i]) { VirtualFree(at[i], 0, MEM_RELEASE); at[i] = NULL; }
            else { size[i] = 0x1000 * (1 + any(n % 2 ? 300 : 40)); if (!(at[i] = VirtualAlloc(NULL, size[i], MEM_RESERVE, PAGE_READWRITE))) return 3; }
        }
        SIZE_T want = 0x1000 * (1 + any(200));
        // The first allocation says which part of the memory it takes; the search starts with the lowest region there.
        char *low = NULL;
        for (int i = 0; i < MANY; i++) if (at[i] && (!low || at[i] < low)) low = at[i];
        char *expected = lowest(low, want), *got = VirtualAlloc(NULL, want, MEM_RESERVE, PAGE_READWRITE);
        if (got > low) bad += check(got, expected, want, "after others came and went");
        VirtualFree(got, 0, MEM_RELEASE);
        char *again = VirtualAlloc(NULL, want, MEM_RESERVE, PAGE_READWRITE);
        bad += check(again, got, want, "again");
        VirtualFree(again, 0, MEM_RELEASE);
    }
    double end = now();
    for (int i = 0; i < MANY; i++) if (at[i] && !VirtualFree(at[i], 0, MEM_RELEASE)) bad++;
    printf("%d regions in %.0f ms, %d larger ones over holes in %.0f ms, checks %.0f ms\n", MANY, filled - start, (MANY + 5) / 6, larger - holes, end - larger);
    // From the bottom each time, this took minutes.
    if (filled - start > 3000 || larger - holes > 3000) { printf("too slow\n"); bad++; }
    bad += from_the_top();
    return bad != 0;
}
