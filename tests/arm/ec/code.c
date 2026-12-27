// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// ARM64EC code that a program makes or changes while it runs, by the last part of Microsoft's "Understanding Arm64EC ABI and assembly
// code": memory of VirtualAlloc2 with MEM_EXTENDED_PARAMETER_EC_CODE, and any other for x86-64 code. And what an adjustor thunk needs.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int failed;
#define CHECK(what, ok) do { if (!(ok)) { printf("wrong: %s\n", what); failed++; } } while (0)
typedef int (*Function)(int);
typedef PVOID(WINAPI *Allocate)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, MEM_EXTENDED_PARAMETER *, ULONG);
typedef BOOLEAN(NTAPI *IsEc)(DWORD64);
typedef DWORD(NTAPI *Grow)(void **, void *, DWORD, DWORD, ULONG_PTR, ULONG_PTR);
static Allocate allocate;
static IsEc is_ec;

__declspec(noinline) static int plus(int a) { return a + 40; }
static int back(int a) { return a * 3; }
static void *ec_memory(SIZE_T size, DWORD kind, DWORD protect) {
    MEM_EXTENDED_PARAMETER p = { 0 };
    p.Type = 5;             // MemExtendedParameterAttributeFlags
    p.ULong64 = 0x40;       // MEM_EXTENDED_PARAMETER_EC_CODE
    return allocate(0, 0, size, kind, protect, &p, 1);
}
static volatile LONG over;
static Function shared;
static DWORD WINAPI caller(void *a) { int n = 0; (void)a; while (!over) { int r = shared(1); if (r < 2 || r > 3) n++; } return (DWORD)n; }

int main(void) {
    setvbuf(stdout, 0, _IONBF, 0);
    allocate = (Allocate)(void *)GetProcAddress(GetModuleHandleA("kernelbase.dll"), "VirtualAlloc2");
    is_ec = (IsEc)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlIsEcCode");
    Grow grow = (Grow)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlAddGrowableFunctionTable");
    CHECK("RtlIsEcCode of the program's own", is_ec && is_ec((DWORD64)(ULONG_PTR)plus) && !is_ec((DWORD64)(ULONG_PTR)&failed) && !is_ec((DWORD64)(ULONG_PTR)allocate));

    // A leaf: add w0, w0, #1; ret.
    DWORD old;
    unsigned *code = ec_memory(0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK("memory for such code", code && is_ec((DWORD64)(ULONG_PTR)code));
    if (!code) return 1;
    code[0] = 0x11000400; code[1] = 0xD65F03C0;
    CHECK("its protection", VirtualProtect(code, 0x10000, PAGE_EXECUTE_READ, &old) && old == PAGE_READWRITE);
    FlushInstructionCache(GetCurrentProcess(), code, 8);
    Function f = (Function)(void *)code;
    CHECK("code that was made", f(5) == 6);
    MEMORY_BASIC_INFORMATION m;
    CHECK("what VirtualQuery says", VirtualQuery(code, &m, sizeof m) && m.Protect == PAGE_EXECUTE_READ && m.RegionSize == 0x10000 && m.State == MEM_COMMIT);
    VirtualProtect(code, 4096, PAGE_READWRITE, &old);
    CHECK("the old protection", old == PAGE_EXECUTE_READ);
    code[0] = 0x11000800;
    VirtualProtect(code, 4096, PAGE_EXECUTE_READ, &old);
    CHECK("code that was changed", f(5) == 7);

    // With all rights at once, the way a program with one page for everything does it.
    unsigned *both = ec_memory(0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    int good = both != 0;
    for (int i = 1; i < 100 && good; i++) {
        both[0] = 0x11000000 | (unsigned)i << 10; both[1] = 0xD65F03C0;
        FlushInstructionCache(GetCurrentProcess(), both, 8);
        good = ((Function)(void *)both)(1) == i + 1;
    }
    CHECK("code in memory with all rights", good && VirtualQuery(both, &m, sizeof m) && m.Protect == PAGE_EXECUTE_READWRITE);
    // Others run it meanwhile.
    HANDLE t[3];
    both[0] = 0x11000400;
    shared = (Function)(void *)both;
    for (int i = 0; i < 3; i++) t[i] = CreateThread(0, 0, caller, 0, 0, 0);
    for (int i = 0; i < 2000; i++) { InterlockedExchange((LONG *)both, i & 1 ? 0x11000400 : 0x11000800); }
    over = 1;
    WaitForMultipleObjects(3, t, TRUE, INFINITE);
    for (int i = 0; i < 3; i++) { DWORD n = 1; GetExitCodeThread(t[i], &n); CHECK("code that others run while it changes", n == 0); }

    // A function that calls, with its entry for unwinding: stp x29, x30, [sp, #-16]!; mov x29, sp; blr x1; ldp x29, x30, [sp], #16; ret.
    static const unsigned calls[] = { 0xA9BF7BFD, 0x910003FD, 0xD63F0020, 0xA8C17BFD, 0xD65F03C0 };
    static struct { unsigned begin, word; } table[1];
    unsigned *more = (unsigned *)((char *)code + 0x2000);
    VirtualProtect(more, 4096, PAGE_READWRITE, &old);
    memcpy(more, calls, sizeof calls);
    VirtualProtect(more, 4096, PAGE_EXECUTE_READ, &old);
    // Packed: 5 instructions, chained, a frame of 16 bytes.
    table[0].begin = 0; table[0].word = 1 | 5 << 2 | 3 << 21 | 1u << 23;
    void *handle = 0;
    CHECK("an entry for it", !grow(&handle, table, 1, 1, (ULONG_PTR)more, (ULONG_PTR)more + 4096));
    int (*through)(int, void *) = (int (*)(int, void *))(void *)more;
    CHECK("a call through it", through(7, (void *)back) == 21);
    ULONG64 base = 0;
    void *entry = RtlLookupFunctionEntry((ULONG64)(ULONG_PTR)more + 8, &base, 0);
    CHECK("its entry", entry == table && base == (ULONG64)(ULONG_PTR)more);

    // Other memory is for x86-64 code: lea eax, [rcx + 2]; ret.
    unsigned char *x = VirtualAlloc(0, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    memcpy(x, "\x8D\x41\x02\xC3", 4);
    CHECK("x86-64 code that was made", !is_ec((DWORD64)(ULONG_PTR)x) && ((Function)(void *)x)(5) == 7);

    // The program's own code, as something that hooks functions changes it: movz w0, #9; ret.
    unsigned *own = (unsigned *)(void *)plus;
    volatile Function call = plus;
    CHECK("a function of its own", call(1) == 41 && is_ec((DWORD64)(ULONG_PTR)own));
    CHECK("which can be made writable", VirtualProtect(own, 8, PAGE_EXECUTE_READWRITE, &old) && old == PAGE_EXECUTE_READ);
    own[0] = 0x52800120; own[1] = 0xD65F03C0;
    VirtualProtect(own, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), own, 8);
    CHECK("and then does something else", call(1) == 9);

    // What was given back is no such memory any more.
    VirtualFree(both, 0, MEM_RELEASE);
    CHECK("memory that is gone", !is_ec((DWORD64)(ULONG_PTR)both));
    // The clock of the page that every process has.
    volatile ULONG64 *clock = (volatile ULONG64 *)(ULONG_PTR)0x7FFE0008;
    ULONG64 first = *clock;
    Sleep(30);
    CHECK("the clock in shared memory", *clock - first >= 200000 && *clock - first < 100000000);
    printf("%d wrong\n", failed);
    return failed;
}
