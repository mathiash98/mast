// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Code that writes code: a loop changes the constant of a function in another page and calls it, many times, with
// the translator. Each call has to see the constant just written. Then functions so small that a block has them within it.
// With a second argument, only this: one thread patches what another runs, four times for that many milliseconds.

#include <pthread.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#include "../state.h"

#define CODE 0x800001000ull
#define MADE 0x800002000ull
#define DATA 0x800003000ull

uint64_t x86_host_clock_page(uint64_t state, uint64_t page) { return 0; }

uint64_t x86_cache(uint64_t what);
uint64_t x86_collect(uint64_t *state);
uint64_t x86_wants_collect(void);

// Runs until something else than a collection stops it.
static uint64_t run(uint64_t *state) {
    uint64_t stop;
    while ((stop = x86_run(state, 0)) == STOP_SAFEPOINT) { x86_collect(state); state[0x320 / 8] = 0; }
    return stop;
}

// Small functions, which a block has within it instead of a call: CALLERS programs that each call one of FUNCTIONS, on their own
// page, on others and across the end of one. Functions and callers change all the time, as the runtime would tell the translator,
// in a code cache that has no room for all of it, and what runs has to be what is there.
#define CALLERS 600
#define FUNCTIONS 400
#define PLACE 0x800100000ull
#define PAGES 256ull
static int functions(uint64_t *state, uint8_t *part, long rounds) {
    if (mmap((void *)PLACE, PAGES << 12, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | MAP_FIXED, -1, 0) == MAP_FAILED) return perror("mmap"), 1;
    for (uint64_t i = 0; i < PAGES; i++) part[(PLACE >> 12) + i & 0xFFFFF] = PAGE_READ | PAGE_EXECUTE;
    memset((void *)PLACE, 0xCC, PAGES << 12);
    static uint32_t constant[FUNCTIONS];
    static int calls[CALLERS];
    // Callers have 64 bytes near the start of a quarter of a page, functions 8 at the end of one, some of them across it.
    #define CALLER(i) (PLACE + ((uint64_t)(i) * 7 % (PAGES * 4 - 4) << 10) + 0x10)
    #define FUNCTION(i) (PLACE + ((uint64_t)(i) * 13 % (PAGES * 4 - 4) << 10) + 0x400 - ((i) % 3 == 0 ? 4 : 16))
    uint64_t collected = x86_cache(0), marks = 0;
    srand(3);
    long wrong = 0;
    for (long n = 0; n < rounds; n++) {
        int f = n < FUNCTIONS ? (int)n : rand() % FUNCTIONS, c = n < CALLERS ? (int)n : rand() % CALLERS;
        if (n < FUNCTIONS || rand() % 4 == 0) {
            // lea eax, [rcx + imm32]; ret
            uint8_t code[7] = {0x8D, 0x81, 0, 0, 0, 0, 0xC3};
            constant[f] = (uint32_t)rand();
            memcpy(code + 2, &constant[f], 4);
            memcpy((void *)FUNCTION(f), code, 7);
            x86_forget(state, FUNCTION(f), 7);
        }
        if (n < CALLERS || rand() % 8 == 0) {
            // mov ecx, 5; call; mov r8, rax; mov ecx, r8d; call; int3
            uint8_t code[] = {0xB9, 5, 0, 0, 0, 0xE8, 0, 0, 0, 0, 0x49, 0x89, 0xC0, 0x44, 0x89, 0xC1, 0xE8, 0, 0, 0, 0, 0xCC};
            calls[c] = n < FUNCTIONS ? (int)(rand() % (n + 1)) : rand() % FUNCTIONS;
            int32_t one = (int32_t)(FUNCTION(calls[c]) - CALLER(c) - 10), two = one - 11;
            memcpy(code + 6, &one, 4);
            memcpy(code + 17, &two, 4);
            memcpy((void *)CALLER(c), code, sizeof code);
            x86_forget(state, CALLER(c), sizeof code);
        }
        // Now and then a breakpoint in a function, which no thread here has on.
        if (rand() % 512 == 0) { uint64_t list[] = {FUNCTION(rand() % FUNCTIONS) + (rand() & 1 ? 6 : 0)}; x86_breaks(state, list, (uint64_t)(rand() & 1)); marks++; }
        for (int k = 0; k < 4; k++) {
            int i = n < CALLERS ? rand() % (int)(n + 1) : rand() % CALLERS;
            state[4] = DATA + 0xF00;
            state[CPU_RIP / 8] = CALLER(i);
            uint64_t stop = run(state);
            uint32_t want = 5 + 2 * constant[calls[i]];
            if (stop != STOP_BREAKPOINT || (uint32_t)state[0] != want || state[4] != DATA + 0xF00) {
                if (wrong++ < 5) printf("changes: round %ld, caller %d of function %d: stop %llu, %08x, and %08x wanted\n", n, i, calls[i], stop, (uint32_t)state[0], want);
            }
        }
    }
    x86_breaks(state, NULL, 0);
    printf("changes: small functions, %ld rounds, %ld wrong, %llu collections, %llu breakpoints, %llu addresses\n", rounds, wrong, x86_cache(0) - collected, marks, x86_cache(3));
    // Once all of it is forgotten, no list has any of it.
    x86_forget(state, PLACE, PAGES << 12);
    x86_forget(state, CODE & ~0xFFFull, 0x3000);
    uint64_t left = x86_cache(3);
    if (left != 0) printf("changes: %llu addresses are left\n", left);
    return wrong != 0 || left > 64;
}

// A page that has functions and data that is written all the time, as packed and protected programs have. What is written is mostly
// data, now and then a function's constant, or an instruction that a jump leads to and that alone says whether the flags before the jump
// matter. Each function has to be what is there, and the blocks that a write has nothing to do with stay.
#define MIXED (PLACE + 0x20000)
#define KINDS 24
static int beside(uint64_t *state, uint8_t *part, long rounds) {
    // At i * 0x80: add ecx, imm32; jz tail; sbb eax, eax or xor eax, eax; ret. Its tail, 0x40 behind that of another: the same two.
    // The data is what lies between.
    static uint32_t constant[KINDS];
    static int sees[KINDS][2];
    static const uint8_t two[2][2] = {{0x31, 0xC0}, {0x19, 0xC0}};
    const uint64_t writer = PLACE + 0x30000;
    #define AT(i) (MIXED + (uint64_t)(i) * 0x80 + 0x10)
    #define TAIL(i) (MIXED + (uint64_t)((i) * 7 % KINDS) * 0x80 + 0x50)
    part[MIXED >> 12 & 0xFFFFF] = PAGE_READ | PAGE_WRITE | PAGE_EXECUTE;
    part[(MIXED >> 12) + 1 & 0xFFFFF] = PAGE_READ | PAGE_WRITE;
    x86_forget(state, MIXED, 0x2000);
    x86_plain(state, MIXED, 0x2000);
    for (int i = 0; i < KINDS; i++) {
        uint8_t code[] = {0x81, 0xC1, 0, 0, 0, 0, 0x74, (uint8_t)(TAIL(i) - AT(i) - 8), 0x31, 0xC0, 0xC3};
        if (TAIL(i) - AT(i) - 8 >= 0x80) { int32_t by = (int32_t)(TAIL(i) - AT(i) - 12); memcpy((void *)AT(i), code, 6); memcpy((void *)(AT(i) + 6), (uint8_t[]){0x0F, 0x84}, 2);
            memcpy((void *)(AT(i) + 8), &by, 4); memcpy((void *)(AT(i) + 12), code + 8, 3); }
        else { memcpy((void *)AT(i), code, sizeof code); memcpy((void *)(AT(i) + 8), (uint8_t[]){0x66, 0x90, 0x66, 0x90, 0x31, 0xC0, 0xC3}, 7); }
        memcpy((void *)TAIL(i), code + 8, 3);
        constant[i] = 0; sees[i][0] = sees[i][1] = 0;
    }
    // Where the instruction after the jump is.
    #define NEXT(i) (AT(i) + 12)
    // mov [rbx], rsi; int3, and with 4, 2 and 16 bytes
    static const uint8_t writes[4][8] = {{0x48, 0x89, 0x33, 0xCC}, {0x89, 0x33, 0xCC}, {0x66, 0x89, 0x33, 0xCC}, {0x0F, 0x11, 0x03, 0xCC}};
    memcpy((void *)writer, writes, sizeof writes);
    x86_forget(state, writer, 32);
    srand(5);
    long wrong = 0, data = 0, code = 0;
    const uint64_t before = x86_cache(6);
    uint64_t calls = 0;
    #define RUN(at) (state[4] = DATA + 0xF00, *(uint64_t *)state[4] = writer + 3, state[CPU_RIP / 8] = (at), run(state))
    for (long n = 0; n < rounds; n++) {
        const int i = rand() % KINDS, what = rand() % 16;
        int how = rand() % 4;
        if (what == 0) { constant[i] = rand() % 3 ? (uint32_t)-(rand() % 4) : (uint32_t)rand() << 1; state[3] = AT(i) + 2; state[6] = constant[i]; how = 1; code++; }
        else if (what < 3) { const int v = rand() & 1; sees[i][what - 1] = v; state[3] = what == 1 ? NEXT(i) : TAIL(i); state[6] = 0; memcpy(&state[6], two[v], 2); how = 2; code++; }
        else { state[3] = rand() % 8 ? MIXED + (uint64_t)(rand() % KINDS) * 0x80 + 0x60 + (uint64_t)(rand() % 0x11) : MIXED + 0xFF0 + (uint64_t)(rand() % 16); state[6] = (uint64_t)rand() * 0x100000001u; data++; }
        if (RUN(writer + (uint64_t)how * 8) != STOP_BREAKPOINT) wrong++;
        // Some rounds only write, and others call what was changed, and another.
        for (int k = 0; k < 2 && n % 1000 < 900; k++) {
            const int f = k ? rand() % KINDS : i;
            const uint32_t x = rand() % 2 ? (uint32_t)(rand() % 4) : (uint32_t)rand() * 2;
            const uint64_t sum = (uint64_t)x + constant[f];
            const uint32_t want = sees[f][(uint32_t)sum == 0] ? (sum >> 32 ? 0xFFFFFFFF : 0) : 0;
            state[1] = x;
            calls++;
            if (RUN(AT(f)) != STOP_BREAKPOINT || (uint32_t)state[0] != want)
                if (wrong++ < 5) printf("changes: write %ld, function %d of %x and %x gave %x, and %x wanted\n", n, f, x, constant[f], (uint32_t)state[0], want);
        }
    }
    const uint64_t made = x86_cache(6) - before;
    printf("changes: a page of code and data, %ld writes of data and %ld of code, %ld wrong, %llu blocks made for %llu calls\n", data, code, wrong, made, calls);
    // Without the ones that stay it would be nearly each call.
    return wrong != 0 || made * 2 > calls;
}

// Programs that go round without a jump back, each until the thread is asked to stop: by a push and a return alone, by a jump through a
// register between two such, and by calls through a register of a function that only returns. One that never looks hangs the runtime.
static void *ask(void *state) {
    usleep(30000);
    __atomic_store_n((uint64_t *)state + 0x320 / 8, 1, __ATOMIC_SEQ_CST);
    return NULL;
}
static int rounds_end(uint64_t *state) {
    static const struct { const char *name; uint8_t code[32]; } all[] = {
        // push rax; ret
        {"push and ret", {0x50, 0xC3}},
        // jmp rcx; at 10: push rax; ret
        {"jmp, push and ret", {0xFF, 0xE1, [0x10] = 0x50, 0xC3}},
        // call rcx; push rax; ret; at 10: lea edx, [rdx + 1]; ret
        {"call, push and ret", {0xFF, 0xD1, 0x50, 0xC3, [0x10] = 0x8D, 0x52, 0x01, 0xC3}},
        // at 0: push rcx; ret; at 10: push rax; ret
        {"two of push and ret", {0x51, 0xC3, [0x10] = 0x50, 0xC3}}};
    int wrong = 0;
    for (int k = 0; k < 4; k++) {
        uint64_t at = PLACE + 0x800;
        memset((void *)at, 0xCC, 64);
        memcpy((void *)at, all[k].code, 32);
        x86_forget(state, at, 64);
        state[0] = at;
        state[1] = at + 0x10;
        state[4] = DATA + 0xF00;
        state[CPU_RIP / 8] = at;
        state[0x320 / 8] = 0;
        pthread_t other;
        pthread_create(&other, NULL, ask, state);
        alarm(10);
        uint64_t stop = x86_run(state, 0);
        alarm(0);
        pthread_join(other, NULL);
        state[0x320 / 8] = 0;
        if (stop != STOP_SAFEPOINT) { printf("changes: %s: stop %llu\n", all[k].name, stop); wrong = 1; }
    }
    printf("changes: programs that go round by returns stop when asked\n");
    return wrong;
}

// One thread runs a function all the time, and another writes its constant and waits until the first has returned the new one. As
// nothing writes or flushes in between, a block that is made of the old bytes and stays is never dropped. The writer is x86 code; or
// the runtime, which changes the rights of the page and back before x86 code writes. The function is long, so that making its block
// takes a while, and called through a register; or short, so that the caller's block has it within it. Two threads, for at most as many
// milliseconds as said, or until the first patch that isn't seen within a second.
#define PATCHED (PLACE + 0x10800)
#define RUNNER (PLACE + 0x20000)
#define WRITER (PLACE + 0x30000)
#define SEEN (PLACE + 0x40000)
#define STACKS (PLACE + 0x50000)
static void *runs(void *state) { return (void *)x86_run(state, 0); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void at_page(uint8_t *part, uint64_t at, uint8_t rights) { part[(at >> 12) & 0xFFFFF] = rights; }
static int patches(const uint64_t *like, uint8_t *part, double most) {
    int wrong = 0;
    for (int how = 0; how < 4; how++) {
        const int within = how & 1, rights = how >> 1;
        _Alignas(16) static uint64_t one[0x400], two[0x400];
        memset(one, 0, sizeof one);
        for (int i = CPU_MXCSR / 8; i <= CPU_NARROW / 8; i++) one[i] = like[i];
        one[CPU_FLAGS / 8] = 0x202;
        memcpy(two, one, sizeof two);
        x86_forget(one, PLACE, PAGES << 12);
        while (x86_wants_collect()) x86_collect(one);
        at_page(part, PATCHED, PAGE_READ | PAGE_WRITE | PAGE_EXECUTE);
        at_page(part, RUNNER, PAGE_READ | PAGE_EXECUTE);
        at_page(part, WRITER, PAGE_READ | PAGE_EXECUTE);
        at_page(part, SEEN, PAGE_READ | PAGE_WRITE);
        at_page(part, STACKS, PAGE_READ | PAGE_WRITE);
        x86_plain(one, PLACE, PAGES << 12);
        // mov eax, imm32; lea r8d, [r8 + 1], 40 times or not at all; ret
        uint8_t *f = (uint8_t *)PATCHED;
        *f++ = 0xB8; memset(f, 0, 4); f += 4;
        for (int i = 0; i < (within ? 0 : 40); i++) { memcpy(f, (uint8_t[]){0x45, 0x8D, 0x40, 0x01}, 4); f += 4; }
        *f = 0xC3;
        // again: call rdi, or call PATCHED; mov [rsi], eax; xor eax, eax; cpuid; jmp again
        uint8_t *c = (uint8_t *)RUNNER;
        if (within) { int32_t by = (int32_t)(PATCHED - RUNNER - 5); *c++ = 0xE8; memcpy(c, &by, 4); c += 4; } else { *c++ = 0xFF; *c++ = 0xD7; }
        memcpy(c, (uint8_t[]){0x89, 0x06, 0x31, 0xC0, 0x0F, 0xA2, 0xEB}, 7); c += 7;
        *c = (uint8_t)(RUNNER - (uint64_t)(c + 1));
        // mov [rbx], esi; int3
        memcpy((void *)WRITER, (uint8_t[]){0x89, 0x33, 0xCC}, 3);
        volatile uint32_t *seen = (uint32_t *)SEEN;
        *seen = 0;
        one[CPU_RIP / 8] = RUNNER; one[4] = STACKS + 0x800; one[6] = SEEN; one[7] = PATCHED;
        two[4] = STACKS + 0xF00; two[3] = PATCHED + 1;
        pthread_t other;
        pthread_create(&other, NULL, runs, one);
        const double start = now();
        uint32_t n = 0;
        int lost = 0, bad = 0, stopped = 0;
        double usual = 0;
        // Each patch makes a block. Once they fill the cache both threads would have to stop for it.
        int full = 0;
        while (!stopped && !full && lost < 50 && (n & 63 || now() - start < most)) {
            n++;
            if (rights) for (int k = 0; k < 2; k++) {
                x86_rights(two, PATCHED & ~0xFFFull, 0x1000, PAGE_READ | PAGE_EXECUTE | (k ? PAGE_WRITE : 0));
                x86_plain(two, PATCHED & ~0xFFFull, 0x1000);
            }
            two[6] = n;
            two[CPU_RIP / 8] = WRITER;
            // How the write went: whether the page had code before it, whether the interpreter did it, and how long it took.
            const int marked = __atomic_load_n(&part[(PATCHED >> 12) & 0xFFFFF], __ATOMIC_ACQUIRE) & PAGE_CODE;
            const uint64_t dropped = x86_cache(7);
            const double begun = now();
            const uint64_t stop = x86_run(two, 0);
            const double took = (now() - begun) * 1e3;
            const int by_interpreter = x86_cache(7) != dropped;
            usual += took;
            if (stop == STOP_SAFEPOINT && x86_wants_collect()) { full = 1; break; }
            if (stop != STOP_BREAKPOINT) { printf("changes: the writer's stop is %llu\n", stop); stopped = 1; }
            uint64_t turns = 0;
            double since = 0;
            int gone = 0;
            while (!stopped && !gone && !full && *seen != n) if ((++turns & 0xFFFF) == 0) {
                if (x86_wants_collect()) { full = 1; break; }
                if (since == 0) since = now(); else if (now() - since > 300) gone = 1;
            }
            if (gone) {
                if (marked || by_interpreter) bad++;
                if (lost++ < 3) printf("changes: patch %u isn't seen: memory has %u, the function gave %u; %s, written by %s in %.2f us, %.2f as a rule\n", n, *(uint32_t *)(PATCHED + 1), *seen,
                    marked ? "the page had code" : "the page had no code yet", by_interpreter ? "the interpreter" : "translated code", took, usual / n);
            }
            // Not always at the same point of the other's work.
            for (volatile uint32_t k = 0; k < n * 7 % 50; k++) {}
        }
        __atomic_store_n(one + 0x320 / 8, 1, __ATOMIC_SEQ_CST);
        pthread_join(other, NULL);
        printf("changes: another thread's patches, %s%s: %u, %s\n", within ? "within the caller's block" : "a function of its own", rights ? ", after new rights" : "", n, lost ? "some were lost" : "all seen");
        // A store of translated code looks before it writes. If the Mac stops its thread between the two for as long as a translation takes,
        // and the page had no code before, that patch is lost: a few in a million here. For any other there is no excuse.
        wrong |= stopped || bad || lost > 1 + (int)(n / 50000);
    }
    return wrong;
}

int main(int argc, char **argv) {
    static uint64_t pages[0x8000];
    static uint8_t part[0x100000];
    long rounds = argc > 1 ? atol(argv[1]) : 10000;
    if (mmap((void *)(CODE & ~0x3FFFull), 0x4000, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | MAP_FIXED, -1, 0) == MAP_FAILED) return 1;
    pages[CODE >> 32] = (uint64_t)part;
    part[(CODE >> 12) & 0xFFFFF] = PAGE_READ | PAGE_EXECUTE;
    part[(MADE >> 12) & 0xFFFFF] = PAGE_READ | PAGE_WRITE | PAGE_EXECUTE;
    part[(DATA >> 12) & 0xFFFFF] = PAGE_READ | PAGE_WRITE;
    // MADE: lea eax, [rcx + imm32]; ret
    static const uint8_t made[] = {0x8D, 0x81, 0, 0, 0, 0, 0xC3};
    memcpy((void *)MADE, made, sizeof made);
    if (argc > 2) {
        // A process of its own, as the cache mustn't want a collection while the other thread runs.
        _Alignas(16) static uint64_t like[0x100];
        like[CPU_MXCSR / 8] = 0x1F80;
        like[CPU_PAGES / 8] = (uint64_t)pages;
        like[CPU_OPCODES / 8] = (uint64_t)x86_opcodes;
        like[CPU_FORMS / 8] = (uint64_t)x86_forms;
        if (mmap((void *)PLACE, PAGES << 12, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | MAP_FIXED, -1, 0) == MAP_FAILED) return perror("mmap"), 1;
        return patches(like, part, atof(argv[2]));
    }
    // CODE: rbx = MADE, rsi = 0, rdi = rounds
    // again: mov [rbx + 2], esi; mov ecx, 1000; call rbx; add r8, rax; inc esi; cmp esi, edi; jne again; int3
    static const uint8_t code[] = {0x89, 0x73, 0x02, 0xB9, 0xE8, 0x03, 0x00, 0x00, 0xFF, 0xD3, 0x49, 0x01, 0xC0,
                                   0xFF, 0xC6, 0x39, 0xFE, 0x75, 0xED, 0xCC};
    memcpy((void *)CODE, code, sizeof code);
    _Alignas(16) static uint64_t state[0x280];
    state[3] = MADE;
    state[4] = DATA + 0xF00;
    state[7] = (uint64_t)rounds;
    state[CPU_RIP / 8] = CODE;
    state[CPU_FLAGS / 8] = 0x202;
    state[CPU_MXCSR / 8] = 0x1F80;
    state[CPU_PAGES / 8] = (uint64_t)pages;
    state[CPU_OPCODES / 8] = (uint64_t)x86_opcodes;
    state[CPU_FORMS / 8] = (uint64_t)x86_forms;
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    uint64_t stop = run(state);
    clock_gettime(CLOCK_MONOTONIC, &b);
    uint64_t want = 0;
    for (long i = 0; i < rounds; i++) want += 1000 + (uint64_t)i;
    double ms = (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6;
    printf("changes: %ld rounds, sum %llu (%llu wanted), stop %llu, %.1f ms\n", rounds, state[8], want, stop, ms);
    int wrong = !(state[8] == want && stop == STOP_BREAKPOINT);

    // A function that writes the instruction after its call, as programs that unpack themselves have: the return has to find
    // the new one, though what follows a call is in the block of the call. Called by its address and through a register.
    // MADE: mov [rbx + 1], esi; ret. What rbx points to is in the caller.
    static const uint8_t writes[] = {0x89, 0x73, 0x01, 0xC3};
    for (int through = 0; through < 2; through++) {
        // again: call MADE, or call rdx and three bytes of nop; mov eax, imm32; add r8, rax; inc esi; cmp esi, edi; jne again; int3
        uint8_t caller[] = {0xE8, 0xFB, 0x0F, 0, 0, 0xB8, 0, 0, 0, 0, 0x49, 0x01, 0xC0, 0xFF, 0xC6, 0x39, 0xFE, 0x75, 0xED, 0xCC};
        if (through) memcpy(caller, (uint8_t[]){0x0F, 0x1F, 0x00, 0xFF, 0xD2}, 5);
        part[(CODE >> 12) & 0xFFFFF] = PAGE_READ | PAGE_WRITE | PAGE_EXECUTE;
        x86_forget(state, CODE, 0x2000);
        memcpy((void *)MADE, writes, sizeof writes);
        memcpy((void *)CODE, caller, sizeof caller);
        state[2] = MADE;
        state[3] = CODE + 5;
        state[4] = DATA + 0xF00;
        state[6] = state[8] = 0;
        state[7] = (uint64_t)rounds;
        state[CPU_RIP / 8] = CODE;
        stop = run(state);
        want = (uint64_t)rounds * (uint64_t)(rounds - 1) / 2;
        printf("changes: after a call%s, sum %llu (%llu wanted), stop %llu\n", through ? " through a register" : "", state[8], want, stop);
        wrong |= !(state[8] == want && stop == STOP_BREAKPOINT);
    }
    return wrong | functions(state, part, rounds * 40) | beside(state, part, rounds * 20) | rounds_end(state);
}
