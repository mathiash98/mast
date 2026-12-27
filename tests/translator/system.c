// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The instructions that read what the kernel has in registers of its own, which any program may use: SGDT, SIDT, SLDT, STR and SMSW. And
// those of the time, of a feature that isn't there, and of segments.
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int checks, failed;
#define CHECK(x) do { checks++; if (!(x)) { failed++; printf("line %d: %s\n", __LINE__, #x); } } while (0)
// The exception of an instruction that `modrm` tells from others with its opcode, 0F 01.
static volatile DWORD stopped;
static LONG CALLBACK stop(EXCEPTION_POINTERS *e) {
    stopped = e->ExceptionRecord->ExceptionCode;
#ifdef _WIN64
    e->ContextRecord->Rip += 3;
#else
    e->ContextRecord->Eip += 3;
#endif
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void times(void) {
    // Each is more than the last, and none is far ahead: a program divides by what it counts between two.
    enum { TIMES = 200000 };
    unsigned long long first = __builtin_ia32_rdtsc(), last = first, equal = 0, back = 0;
    LARGE_INTEGER f, one, two;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&one);
    unsigned aux = 77;
    for (int i = 0; i < TIMES; i++) {
        unsigned long long now = i & 1 ? __builtin_ia32_rdtsc() : __builtin_ia32_rdtscp(&aux);
        equal += now == last; back += now < last; last = now;
    }
    CHECK(!equal && !back);
    // The processor is one that there is, and for a thread that bound itself to one, that.
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    CHECK(aux < info.dwNumberOfProcessors);
    for (DWORD i = 0; i < info.dwNumberOfProcessors; i++) {
        SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << i);
        __builtin_ia32_rdtscp(&aux);
        CHECK(aux == i && GetCurrentProcessorNumber() == i);
    }
    SetThreadAffinityMask(GetCurrentThread(), info.dwActiveProcessorMask);
    // The rate over a sleep is the same as over that loop's end: it wasn't ahead by more than a few hundred.
    unsigned long long end = __builtin_ia32_rdtsc();
    QueryPerformanceCounter(&two);
    Sleep(100);
    unsigned long long later = __builtin_ia32_rdtsc();
    LARGE_INTEGER three;
    QueryPerformanceCounter(&three);
    double fast = (double)(end - first) / (double)(two.QuadPart - one.QuadPart), slow = (double)(later - end) / (double)(three.QuadPart - two.QuadPart);
    CHECK(fast > slow * 0.9 && fast < slow * 1.1);
    unsigned a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(0x80000001), "2"(0));
    CHECK((d >> 27 & 1) && IsProcessorFeaturePresent(32));
}
static void lines(void) {
    // Memory that two threads use is laid out by the size of a line: the same by CPUID and by Windows.
    unsigned a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(1), "2"(0));
    const unsigned line = (b >> 8 & 0xFF) * 8;
    static SYSTEM_LOGICAL_PROCESSOR_INFORMATION it[256];
    DWORD size = sizeof it;
    int caches = 0;
    CHECK(GetLogicalProcessorInformation(it, &size));
    for (unsigned i = 0; i < size / sizeof *it; i++) if (it[i].Relationship == RelationCache) { caches++; CHECK(it[i].Cache.LineSize == line); }
    CHECK(caches > 0 && line == 64);
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(5), "2"(0));
    CHECK(a == line && b == line);
}
int main(void) {
    unsigned char t[16];
    int size = sizeof(void *) + 2;
    unsigned short limit;
    ULONG_PTR base;
    memset(t, 0xCC, sizeof t); base = 0;
    __asm__ volatile("sgdt %0" : "+m"(t));
    memcpy(&limit, t, 2); memcpy(&base, t + 2, sizeof base);
    CHECK(limit == 0x57 && t[size] == 0xCC && t[size - 1] != 0xCC);
#ifdef _WIN64
    CHECK(base >> 47 == 0x1FFFF);       // the kernel's half
#endif
    memset(t, 0xCC, sizeof t); base = 0;
    __asm__ volatile("sidt %0" : "+m"(t));
    memcpy(&limit, t, 2);
    CHECK(limit == 0xFFF && t[size] == 0xCC);
    unsigned int whole = 0xAAAAAAAA; unsigned short half = 0xAAAA;
    __asm__ volatile("smsw %0" : "=r"(whole)); CHECK((whole & 0xFFFF) == 0x33);
    __asm__ volatile("smsw %0" : "=m"(half)); CHECK(half == 0x33);
    __asm__ volatile("str %0" : "=r"(whole)); CHECK(whole == 0x40);
    __asm__ volatile("str %0" : "=m"(half)); CHECK(half == 0x40);
    __asm__ volatile("sldt %0" : "=r"(whole)); CHECK(whole == 0);
    half = 0xAAAA; __asm__ volatile("sldt %0" : "=m"(half)); CHECK(half == 0);
    times();
    lines();
    // `xend` of RTM, which CPUID doesn't tell of, and `xsetbv` and `swapgs`, which are the kernel's.
    PVOID h = AddVectoredExceptionHandler(1, stop);
    stopped = 0; __asm__ volatile(".byte 0x0F, 0x01, 0xD5"); CHECK(stopped == EXCEPTION_ILLEGAL_INSTRUCTION);
    stopped = 0; __asm__ volatile(".byte 0x0F, 0x01, 0xD1" : : "a"(7), "c"(0), "d"(0)); CHECK(stopped == EXCEPTION_PRIV_INSTRUCTION);
#ifdef _WIN64
    stopped = 0; __asm__ volatile(".byte 0x0F, 0x01, 0xF8"); CHECK(stopped == EXCEPTION_PRIV_INSTRUCTION);
    // The selector 0, and segments on the stack. The TEB is still there after it.
    stopped = 0;
    unsigned long long x = ~0ull, y = ~0ull;
    void *teb = (void *)NtCurrentTeb();
    __asm__ volatile("mov %%ds, %%ecx\n mov %%ecx, %%ds\n xor %%eax, %%eax\n mov %%eax, %%ds\n mov %%eax, %%es\n mov %%eax, %%fs\n mov %%ecx, %%ds\n mov %%ecx, %%es" : : : "eax", "ecx");
    __asm__ volatile("push %%gs\n pop %0\n push %%fs\n pop %1\n push %%gs\n pop %%gs" : "=r"(x), "=r"(y));
    CHECK(!stopped && x == 0x2B && (y == 0x53 || y == 0) && teb == (void *)NtCurrentTeb() && GetCurrentThreadId());
#endif
    RemoveVectoredExceptionHandler(h);
    printf("system: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
