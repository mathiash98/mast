// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Blocks of all sizes from several threads and heaps at once: what is in a block stays, no two blocks lie over each other, the sizes and
// the walk are right, and freed memory serves other sizes and goes back. `blocks.exe TURNS [SEED]`.
#include <windows.h>
#include <malloc.h>
#include <psapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static LONG checks, failures;
#define CHECK(c) do { InterlockedIncrement(&checks); if (!(c)) { InterlockedIncrement(&failures); printf("  failed: %s, line %d, error %lu\n", #c, __LINE__, GetLastError()); } } while (0)

enum { THREADS = 8, HEAPS = 6, SLOTS = 256, OWN = 48 };
typedef struct { unsigned char *at; SIZE_T size; unsigned seed; int heap; } Block;
static HANDLE heaps[HEAPS], go;
static Block *volatile shared[SLOTS];
static unsigned base;
static int turns;

static unsigned next(unsigned *s) { *s = *s * 1664525 + 1013904223; return *s >> 8; }
static SIZE_T some_size(unsigned *s) {
    static const SIZE_T edges[] = { 0, 1, 16, 1008, 1024, 1025, 4080, 4096, 16368, 16384, 16385, 32768, 65520, 65536, 262128, 262144, 262145, 300000 };
    unsigned kind = next(s) % 100;
    if (kind < 50) return next(s) % 1100;
    if (kind < 75) return next(s) % 17000;
    if (kind < 90) return next(s) % 70000;
    if (kind < 94) return next(s) % 270000;
    if (kind < 95) return next(s) % 1500000;
    return edges[next(s) % (sizeof edges / sizeof *edges)];
}
// Each 8 bytes are of the block's own seed and their place. Long blocks are looked at here and there, and at both ends.
static uint64_t word(unsigned seed, SIZE_T i) { return (seed + 1) * 0x9E3779B97F4A7C15ull ^ i * 0xC2B2AE3D27D4EB4Full; }
static SIZE_T step(SIZE_T i, SIZE_T size) { return size > 20000 && i > 512 && i + 1024 < size ? 1000 : 8; }
static void paint(Block *b) {
    SIZE_T i = 0;
    for (; i + 8 <= b->size; i += step(i, b->size)) { uint64_t v = word(b->seed, i); memcpy(b->at + i, &v, 8); }
    for (i = b->size & ~(SIZE_T)7; i < b->size; i++) b->at[i] = (unsigned char)(b->seed + i);
}
static int painted(const Block *b, SIZE_T size) {
    // As it was painted for b->size, of which `size` bytes are still there.
    SIZE_T i = 0;
    for (; i + 8 <= size && i + 8 <= b->size; i += step(i, b->size)) { uint64_t v = word(b->seed, i), had; memcpy(&had, b->at + i, 8); if (had != v) return 0; }
    for (i = b->size & ~(SIZE_T)7; i < b->size && i < size; i++) if (b->at[i] != (unsigned char)(b->seed + i)) return 0;
    return 1;
}
static int zero(const unsigned char *p, SIZE_T from, SIZE_T to) { for (SIZE_T i = from; i < to; i++) if (p[i]) return 0; return 1; }

static LONG bad[10];
static void wrong(int what) { InterlockedIncrement(&bad[what]); }
static int get(Block *b, unsigned *s, int heap) {
    int clear = next(s) % 3 == 0;
    b->heap = heap; b->size = some_size(s); b->seed = next(s);
    b->at = HeapAlloc(heaps[heap], clear ? HEAP_ZERO_MEMORY : 0, b->size);
    if (!b->at || (uintptr_t)b->at % MEMORY_ALLOCATION_ALIGNMENT) { wrong(0); b->at = NULL; return 0; }
    if (clear && !zero(b->at, 0, b->size)) wrong(1);
    paint(b);
    return 1;
}
static void drop(Block *b) {
    if (!painted(b, b->size)) wrong(2);
    if (HeapSize(heaps[b->heap], 0, b->at) != b->size) wrong(3);
    if (!HeapFree(heaps[b->heap], 0, b->at)) wrong(4);
    b->at = NULL;
}
static void change(Block *b, unsigned *s) {
    SIZE_T to = next(s) % 3 ? some_size(s) : b->size + next(s) % (b->size / 4 + 40);
    DWORD flags = (next(s) % 4 ? 0 : HEAP_ZERO_MEMORY) | (next(s) % 6 ? 0 : HEAP_REALLOC_IN_PLACE_ONLY);
    unsigned char *q = HeapReAlloc(heaps[b->heap], flags, b->at, to);
    if (!q) {
        // Only a block that has to stay where it is may have no room, and then it is as it was.
        if (!(flags & HEAP_REALLOC_IN_PLACE_ONLY)) wrong(5);
        if (!painted(b, b->size)) wrong(6);
        return;
    }
    if (flags & HEAP_REALLOC_IN_PLACE_ONLY && q != b->at) wrong(7);
    b->at = q;
    if (!painted(b, to < b->size ? to : b->size)) wrong(6);
    if (flags & HEAP_ZERO_MEMORY && to > b->size && !zero(q, b->size, to)) wrong(8);
    b->size = to; b->seed = next(s);
    paint(b);
}
static DWORD WINAPI worker(void *me) {
    unsigned s = base + (unsigned)(uintptr_t)me * 7919 + 1;
    Block own[OWN] = { { 0 } };
    HANDLE mine = NULL;
    void *held[40];
    WaitForSingleObject(go, INFINITE);
    for (int i = 0; i < turns; i++) {
        Block *b = &own[next(&s) % OWN];
        unsigned what = next(&s) % 64;
        if (!b->at) { get(b, &s, next(&s) % HEAPS); continue; }
        if (what < 20) change(b, &s);
        else if (what < 40) {
            // Another thread changes it or frees it.
            Block *c = malloc(sizeof *c);
            *c = *b; b->at = NULL;
            c = InterlockedExchangePointer((void *volatile *)&shared[next(&s) % SLOTS], c);
            if (c) { *b = *c; free(c); if (next(&s) % 2) change(b, &s); }
        } else if (what < 63) drop(b);
        else {
            // A heap of its own comes and goes meanwhile.
            mine = HeapCreate(0, 0, 0);
            if (!mine) { wrong(9); continue; }
            for (int k = 0; k < 40; k++) { held[k] = HeapAlloc(mine, HEAP_ZERO_MEMORY, some_size(&s) % 100000 + 8); if (held[k]) *(uint64_t *)held[k] = (uintptr_t)mine + k; else wrong(9); }
            for (int k = 0; k < 40; k += 2) if (held[k]) HeapFree(mine, 0, held[k]);
            for (int k = 1; k < 40; k += 2) if (held[k] && *(uint64_t *)held[k] != (uintptr_t)mine + k) wrong(9);
            if (!HeapValidate(mine, 0, NULL) || !HeapDestroy(mine)) wrong(9);
        }
    }
    for (int k = 0; k < OWN; k++) if (own[k].at) drop(&own[k]);
    return 0;
}
static SIZE_T footprint(void) { PROCESS_MEMORY_COUNTERS m = { sizeof m }; GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m); return m.PagefileUsage >> 20; }

static void together(void) {
    HANDLE t[THREADS];
    static const char *const what[] = { "no block", "a new block isn't zero", "contents", "size", "free", "no other size", "contents after another size", "moved", "the new part isn't zero", "a heap of its own" };
    go = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (int i = 0; i < HEAPS; i++) heaps[i] = i ? HeapCreate(0, 0, 0) : GetProcessHeap();
    for (intptr_t i = 0; i < THREADS; i++) t[i] = CreateThread(NULL, 0, worker, (void *)i, 0, NULL);
    SetEvent(go);
    // The heaps are looked at while all of this goes on.
    while (WaitForMultipleObjects(THREADS, t, TRUE, 50) == WAIT_TIMEOUT) for (int i = 0; i < HEAPS; i++) CHECK(HeapValidate(heaps[i], 0, NULL));
    for (int i = 0; i < THREADS; i++) CloseHandle(t[i]);
    for (int i = 0; i < 10; i++) if (bad[i]) { printf("  %ld times: %s\n", bad[i], what[i]); failures++; }
    int count[HEAPS] = { 0 };
    for (int i = 0; i < SLOTS; i++) if (shared[i]) count[shared[i]->heap]++;
    for (int i = 1; i < HEAPS; i++) {
        // What the walk finds in use is what is still there, once each and with its size.
        PROCESS_HEAP_ENTRY e = { 0 };
        int found = 0;
        unsigned char *last = NULL;
        while (HeapWalk(heaps[i], &e)) {
            CHECK((unsigned char *)e.lpData != last);
            last = e.lpData;
            if (!(e.wFlags & PROCESS_HEAP_ENTRY_BUSY)) continue;
            found++;
            int k = 0;
            while (k < SLOTS && !(shared[k] && shared[k]->at == e.lpData)) k++;
            CHECK(k < SLOTS && shared[k]->size == e.cbData && painted(shared[k], shared[k]->size));
        }
        CHECK(GetLastError() == ERROR_NO_MORE_ITEMS);
        CHECK(found == count[i]);
        CHECK(HeapValidate(heaps[i], 0, NULL));
    }
    for (int i = 0; i < SLOTS; i++) if (shared[i]) { CHECK(painted(shared[i], shared[i]->size) && HeapFree(heaps[shared[i]->heap], 0, shared[i]->at)); free(shared[i]); shared[i] = NULL; }
    for (int i = 0; i < HEAPS; i++) CHECK(HeapValidate(heaps[i], 0, NULL));
    for (int i = 1; i < HEAPS; i++) CHECK(HeapDestroy(heaps[i]));
}

// 100 MB of one size after the other: a 32-bit program ran out of addresses, and a 64-bit one kept all that it ever had.
static void sizes(void) {
    static void *p[60000];
    static const int bytes[] = { 200, 900, 2000, 3000, 5000, 7000, 10000, 14000, 20000, 28000, 40000, 56000, 80000, 100000, 128000, 160000, 200000, 250000, 400000 };
    SIZE_T total = 100 << 20, before = footprint(), highest = 0;
    int fails = 0;
    for (int k = 0; k < 2; k++) for (int i = 0; i < (int)(sizeof bytes / sizeof *bytes); i++) {
        int n = (int)(total / bytes[i]);
        if (n > 60000) n = 60000;
        for (int j = 0; j < n; j++) { p[j] = HeapAlloc(GetProcessHeap(), 0, bytes[i]); if (!p[j]) { fails++; continue; } for (int o = 0; o < bytes[i]; o += 4096) ((char *)p[j])[o] = 1; }
        SIZE_T now = footprint();
        if (now > highest) highest = now;
        for (int j = 0; j < n; j++) if (p[j] && !HeapFree(GetProcessHeap(), 0, p[j])) fails++;
    }
    CHECK(!fails);
    CHECK(HeapValidate(GetProcessHeap(), 0, NULL));
    SIZE_T after = footprint();
    if (highest > before + 200 || after > before + 40) { printf("  footprint: %u MB before, %u at most, %u after\n", (unsigned)before, (unsigned)highest, (unsigned)after); failures++; }
    CHECK(HeapCompact(GetProcessHeap(), 0) != 0);
}

// Another size without another place.
static void places(void) {
    HANDLE h = HeapCreate(0, 0, 0);
    static const SIZE_T from[] = { 1000, 3000, 30000, 200000, 300000, 3000000 };
    for (int i = 0; i < 6; i++) {
        // A smaller block is always where it was.
        unsigned char *p = HeapAlloc(h, 0, from[i]), *q;
        memset(p, 0x5A, from[i]);
        q = HeapReAlloc(h, HEAP_REALLOC_IN_PLACE_ONLY, p, from[i] / 2);
        CHECK(q == p && HeapSize(h, 0, p) == from[i] / 2 && p[from[i] / 2 - 1] == 0x5A);
        CHECK(HeapReAlloc(h, HEAP_REALLOC_IN_PLACE_ONLY, p, from[i] * 100) == NULL && HeapSize(h, 0, p) == from[i] / 2);
        CHECK(HeapFree(h, 0, p) && HeapValidate(h, 0, NULL));
    }
    // One that grows by and by moves a few times only.
    unsigned char *p = HeapAlloc(h, 0, 1 << 20);
    int moves = 0;
    memset(p, 1, 1 << 20);
    for (SIZE_T size = 1 << 20; size < 24 << 20; size += 65536) {
        unsigned char *q = HeapReAlloc(h, 0, p, size + 65536);
        CHECK(q != NULL);
        if (!q) break;
        moves += q != p; p = q;
        p[size] = (unsigned char)(size >> 16);
    }
    CHECK(moves <= 20);
    int right = 1;
    for (SIZE_T size = 1 << 20; size < 24 << 20; size += 65536) right &= p[size] == (unsigned char)(size >> 16);
    CHECK(right && p[0] == 1 && p[(1 << 20) - 1] == 1);
    CHECK(HeapFree(h, 0, p) && HeapDestroy(h));
}

// A thread that is stopped anywhere in its calls, and gets the registers that it has, goes on as if nothing had been.
static volatile LONG over;
static DWORD WINAPI busy(void *unused) {
    static const SIZE_T sizes[] = { 24, 1500, 5000, 20000, 100000 };
    unsigned char *p[5] = { 0 };
    for (int i = 0; !over; i++) {
        int k = i % 5;
        if (p[k] && (HeapSize(GetProcessHeap(), 0, p[k]) != sizes[k] || p[k][0] != k || !HeapFree(GetProcessHeap(), 0, p[k]))) return 1;
        p[k] = HeapAlloc(GetProcessHeap(), 0, sizes[k]);
        if (!p[k]) return 2;
        p[k][0] = (unsigned char)k;
    }
    return 0;
}
static void stopped(void) {
    HANDLE t[2];
    for (int i = 0; i < 2; i++) t[i] = CreateThread(NULL, 0, busy, NULL, 0, NULL);
    for (int i = 0; i < turns / 4; i++) {
        CONTEXT c;
        c.ContextFlags = CONTEXT_FULL;
        HANDLE one = t[i & 1];
        CHECK(SuspendThread(one) != (DWORD)-1);
        CHECK(GetThreadContext(one, &c));
#ifdef _WIN64
        // Only these take blocks without the runtime's lock. A 32-bit thread under Rosetta 2 rarely ends at address 0 after this, heap or not.
        CHECK(SetThreadContext(one, &c));
#endif
        CHECK(ResumeThread(one) != (DWORD)-1);
        if (WaitForSingleObject(one, 0) != WAIT_TIMEOUT) break;
    }
    over = 1;
    for (int i = 0; i < 2; i++) { DWORD code = 99; WaitForSingleObject(t[i], INFINITE); CHECK(GetExitCodeThread(t[i], &code) && code == 0); }
}

int main(int argc, char **argv) {
    turns = argc > 1 ? atoi(argv[1]) : 20000;
    base = argc > 2 ? strtoul(argv[2], NULL, 10) : 1;
    places();
    sizes();
    together();
    stopped();
    printf("blocks: %ld failed\n", failures);
    return failures != 0;
}
