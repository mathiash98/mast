// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Things that meet in a thread: a fault, a breakpoint or a system call at the moment that another thread stops this one; and a stack that
// grows by the first instructions of a function; and what is in the registers of x87 meanwhile. Then all code flushed at once, and memory
// below 1 TB.
#include <windows.h>
#include <winternl.h>

#include <stdio.h>
#include <string.h>

static int wrong;
#define CHECK(x) do { if (!(x)) { wrong++; printf("meet.c:%d: %s (error %lu)\n", __LINE__, #x, GetLastError()); } } while (0)
#ifdef _WIN64
#define PC Rip
#define ACC Rax
#else
#define PC Eip
#define ACC Eax
#endif

static volatile LONG faults, breaks, others, ends;
static unsigned char *code;
static LONG CALLBACK handler(EXCEPTION_POINTERS *e) {
    CONTEXT *c = e->ContextRecord;
    ULONG_PTR at = (ULONG_PTR)e->ExceptionRecord->ExceptionAddress - (ULONG_PTR)code;
    if (at >= 4096) return EXCEPTION_CONTINUE_SEARCH;
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && at == 0) { InterlockedIncrement(&faults); c->PC += 2; }
    else if (e->ExceptionRecord->ExceptionCode == EXCEPTION_BREAKPOINT && at == 16) { InterlockedIncrement(&breaks); c->PC = (ULONG_PTR)code + 17; }
    else { InterlockedIncrement(&others); return EXCEPTION_CONTINUE_SEARCH; }
    return EXCEPTION_CONTINUE_EXECUTION;
}
enum { TURNS = 20000 };
static volatile LONG lost;
static DWORD WINAPI faulty(void *unused) {
    (void)unused;
    // mov eax, [eax or rax]; ret, with 0 there: the handler goes on behind the load.
    for (int i = 0; i < TURNS; i++) ((int (*)(void))(code + 32))();
    for (int i = 0; i < TURNS; i++) ((void (*)(void))(code + 16))();
#ifdef _WIN64
    // NtReleaseSemaphore by its number, with an instruction of its own: the count tells one that wasn't made, or was made twice. Rosetta
    // skipped one in some 200,000.
    LONG (*service)(HANDLE, LONG, LONG *) = (void *)(code + 64);
    HANDLE h = CreateSemaphoreA(NULL, 0, 0x7FFFFFFF, NULL);
    for (LONG i = 0, want = 0; i < 20 * TURNS; i++) {
        LONG was = -1, said = service(h, 1, &was);
        if (said || was != want) InterlockedIncrement(&lost);
        if (!said) want = was + 1;
    }
    CloseHandle(h);
#endif
    InterlockedIncrement(&ends);
    return 0;
}
static void meetings(void) {
    code = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    memset(code, 0x90, 4096);
    memcpy(code, "\x8B\x00\xC3", 3);
    memcpy(code + 16, "\xCC\xC3", 2);
    memcpy(code + 32, "\x31\xC0\xEB\xDC", 4);    // xor eax, eax; jmp code
#ifdef _WIN64
    const unsigned char *stub = (void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtReleaseSemaphore");
    memcpy(code + 64, "\x4C\x8B\xD1\xB8", 4);    // mov r10, rcx; mov eax, number; syscall; ret
    CHECK(stub && !memcmp(stub, code + 64, 4));
    memcpy(code + 68, stub + 4, 4);
    memcpy(code + 72, "\x0F\x05\xC3", 3);
#endif
    void *seen = AddVectoredExceptionHandler(1, handler);
    HANDLE t[2];
    for (int i = 0; i < 2; i++) t[i] = CreateThread(NULL, 0, faulty, NULL, 0, NULL);
    DWORD stops = 0;
    while (ends < 2 && stops < 100000000) {
        for (int i = 0; i < 2; i++) if (SuspendThread(t[i]) != (DWORD)-1) {
            CONTEXT c;
            c.ContextFlags = CONTEXT_CONTROL;
            GetThreadContext(t[i], &c);
            ResumeThread(t[i]);
            stops++;
        }
    }
    WaitForMultipleObjects(2, t, TRUE, INFINITE);
    RemoveVectoredExceptionHandler(seen);
    printf("meetings: %ld faults, %ld breakpoints, %ld calls wrong, %lu stops\n", faults, breaks, lost, stops);
    CHECK(faults == 2 * TURNS && breaks == 2 * TURNS && !others && !lost);
}

// Each call has a frame of another size, so that the guard page is met at every push there is.
static __attribute__((noinline)) int deep(int n, volatile char *before) {
    volatile char here[40 + 8];
    here[n & 31] = (char)n;
    __asm__ volatile("" ::: "bx", "si", "di"
#ifdef _WIN64
        , "r12", "r13", "r14", "r15"
#endif
    );
    return n ? deep(n - 1, here) + here[n & 31] - (char)n + 1 : before != here;
}
static DWORD WINAPI grows(void *p) {
    volatile char *room = __builtin_alloca((ULONG_PTR)p * 16 + 16);
    room[0] = 0;
    return deep(6000, room);
}
static void *fiber_back;
static DWORD fiber_said;
static void CALLBACK grows_too(void *p) { fiber_said = grows(p); SwitchToFiber(fiber_back); }
static void stacks(void) {
    int bad = 0;
    for (ULONG_PTR i = 0; i < 256; i++) {
        DWORD said = 0;
        HANDLE t = CreateThread(NULL, 0x200000, grows, (void *)(i % 256), STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        WaitForSingleObject(t, INFINITE);
        GetExitCodeThread(t, &said);
        CloseHandle(t);
        bad += said != 6001;
    }
    fiber_back = ConvertThreadToFiber(NULL);
    for (ULONG_PTR i = 0; i < 64; i++) {
        void *f = CreateFiberEx(0, 0x200000, 0, grows_too, (void *)i);
        fiber_said = 0;
        SwitchToFiber(f);
        bad += fiber_said != 6001;
        DeleteFiber(f);
    }
    ConvertFiberToThread();
    printf("stacks: %d wrong\n", bad);
    CHECK(!bad);
}

// Three numbers on the stack of x87, where 32-bit programs compute, over whatever stops the thread there.
static const double numbers[3] = { 1.5, 2.5, 3.5 };
static volatile int first_ones, ready, told;
static LONG CALLBACK looks(EXCEPTION_POINTERS *e) {
    ULONG_PTR at = (ULONG_PTR)e->ExceptionRecord->ExceptionAddress - (ULONG_PTR)code;
    CONTEXT *c = e->ContextRecord;
#ifdef _WIN64
    const void *top = &c->FltSave.FloatRegisters[0];
#else
    const void *top = c->FloatSave.RegisterArea;
#endif
    static const unsigned char three[10] = { 0, 0, 0, 0, 0, 0, 0, 0xE0, 0x00, 0x40 };    // 3.5
    if (at != 0 && at != 16) return EXCEPTION_CONTINUE_SEARCH;
    first_ones += !memcmp(top, three, 10);
    c->PC = (ULONG_PTR)code + (at ? 17 : 2);
    return EXCEPTION_CONTINUE_EXECUTION;
}
#define AROUND(what, ...) __asm__ volatile("fninit; fldl %3; fldl %4; fldl %5; " what "; fstpl %0; fstpl %1; fstpl %2; fninit" \
    : "=m"(got[0]), "=m"(got[1]), "=m"(got[2]) : "m"(numbers[0]), "m"(numbers[1]), "m"(numbers[2]), __VA_ARGS__ : "eax", "memory")
static int kept(const double *got) { return got[0] == 3.5 && got[1] == 2.5 && got[2] == 1.5; }
static DWORD WINAPI counts(void *unused) {
    (void)unused;
    DWORD good = 0;
    for (int i = 1; i <= 50; i++) {
        double got[3] = { 0 };
        AROUND("movl %6, %7; 1: cmpl %6, %8; jne 1b", "r"(i), "m"(ready), "m"(told));
        good += kept(got);
    }
    return good;
}
static void x87(void) {
    code = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    memcpy(code, "\x8B\x00\xC3", 3);
    memcpy(code + 16, "\xCC\xC3", 2);
    memcpy(code + 32, "\x31\xC0\xEB\xDC", 4);
    void *seen = AddVectoredExceptionHandler(1, looks);
    int faulted = 0, broke = 0;
    for (int i = 0; i < 20; i++) {
        double got[3] = { 0 };
        AROUND("call *%6", "r"(code + 32));
        faulted += kept(got);
        AROUND("call *%6", "r"(code + 16));
        broke += kept(got);
    }
    RemoveVectoredExceptionHandler(seen);
    HANDLE t = CreateThread(NULL, 0, counts, NULL, 0, NULL);
    DWORD stopped = 0;
    for (int i = 1; i <= 50; i++) {
        while (ready != i) SwitchToThread();
        SuspendThread(t);
        CONTEXT c;
        c.ContextFlags = CONTEXT_CONTROL;
        GetThreadContext(t, &c);
        ResumeThread(t);
        told = i;
    }
    WaitForSingleObject(t, INFINITE);
    GetExitCodeThread(t, &stopped);
    CloseHandle(t);
    printf("numbers of x87: kept over %d of 20 faults, %d of 20 breakpoints and %lu of 50 stops, and right in %d of 40 contexts\n", faulted, broke, stopped, first_ones);
    CHECK(faulted == 20 && broke == 20 && stopped == 50 && first_ones == 40);
}

static void flushes(void) {
    unsigned char *f = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    memcpy(f, "\xB8\x01\x00\x00\x00\xC3", 6);
    DWORD from = GetTickCount();
    int sum = 0;
    for (int i = 0; i < 20; i++) {
        f[1] = (unsigned char)i;
        CHECK(FlushInstructionCache(GetCurrentProcess(), NULL, 0));
        sum += ((int (*)(void))f)();
    }
    DWORD took = GetTickCount() - from;
    CHECK(sum == 190 && took < 5000);
    printf("20 flushes of everything: %lu ms\n", took);
}

static void below(void) {
#ifdef _WIN64
    struct { void *low, *high; SIZE_T align; } l = { NULL, (void *)0xFFFFFFFFFF, 0 };
    struct { ULONG64 type; void *of; } e = { 1, &l };
    void *(WINAPI *alloc)(HANDLE, void *, SIZE_T, ULONG, ULONG, void *, ULONG) = (void *)GetProcAddress(GetModuleHandleA("kernelbase.dll"), "VirtualAlloc2");
    MEMORY_BASIC_INFORMATION m;
    // What the Mac has at 512 GB may be in the way, and rarely is.
    SIZE_T size = 256ull << 30;
    char *p = alloc(NULL, NULL, size, MEM_RESERVE, PAGE_NOACCESS, &e, 1);
    CHECK(p && (ULONG_PTR)p + size <= 0x10000000000);
    if (!p) return;
    CHECK(VirtualAlloc(p + size - 65536, 65536, MEM_COMMIT, PAGE_READWRITE) == p + size - 65536);
    p[size - 1] = 5;
    CHECK(VirtualQuery(p, &m, sizeof m) && m.State == MEM_RESERVE && m.BaseAddress == p && m.RegionSize == size - 65536);
    CHECK(VirtualQuery(p + size - 1, &m, sizeof m) && m.State == MEM_COMMIT && m.AllocationBase == p);
    // The Mac may read and write what is there by a descriptor of its own.
    HANDLE r, w;
    DWORD n;
    CHECK(CreatePipe(&r, &w, NULL, 0) && WriteFile(w, p + size - 1, 1, &n, NULL) && ReadFile(r, p + size - 2, 1, &n, NULL) && p[size - 2] == 5);
    CHECK(VirtualFree(p, 0, MEM_RELEASE));
    CHECK(VirtualQuery(p, &m, sizeof m) && m.State == MEM_FREE);
    // All there is, piece by piece, is in order.
    ULONG_PTR at = 0;
    while (VirtualQuery((void *)at, &m, sizeof m)) { CHECK((ULONG_PTR)m.BaseAddress == at && m.RegionSize); at += m.RegionSize; }
    CHECK(at >= 0x7FFFFFFE0000);
    printf("256 GB below 1 TB: at %p\n", p);
#endif
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    flushes();
    below();
    stacks();
    x87();
    meetings();
    printf("meet: %d wrong\n", wrong);
    return wrong != 0;
}
