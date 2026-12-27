// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// tests/intel/clock.c: the clocks of KUSER_SHARED_DATA at 7FFE0000h, which programs read by themselves. They are right whenever somebody
// looks, also long after the last look, and a program that sleeps takes no processor for them.
#include <windows.h>
#include <stdio.h>

// InterruptTime at 8, as its three parts say.
static ULONGLONG interrupt_time(void) {
    volatile LONG *k = (volatile LONG *)0x7FFE0008;
    LONG high, low;
    do { high = k[1]; low = k[0]; } while (high != k[2]);
    return (ULONGLONG)high << 32 | (ULONG)low;
}
static ULONGLONG processor(void) {
    FILETIME made, ended, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user);
    return (((ULONGLONG)kernel.dwHighDateTime << 32 | kernel.dwLowDateTime) + ((ULONGLONG)user.dwHighDateTime << 32 | user.dwLowDateTime)) / 10;
}
int main(void) {
    int bad = 0;
    // By a function that gets the address, before anybody looked.
    ULONGLONG copy = 0;
    SIZE_T got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (void *)0x7FFE0008, &copy, 8, &got) || got != 8 || !copy) { bad++; printf("FAILED: the first ReadProcessMemory: %lu, %llx\n", GetLastError(), copy); }
    LARGE_INTEGER hz, from, now;
    QueryPerformanceFrequency(&hz);
    ULONGLONG first = interrupt_time();
    QueryPerformanceCounter(&from);
    for (int i = 1; i <= 3; i++) {
        Sleep(1400);
        ULONGLONG at = interrupt_time();
        QueryPerformanceCounter(&now);
        LONGLONG off = (LONGLONG)(at - first) / 10000 - (now.QuadPart - from.QuadPart) * 1000 / hz.QuadPart;
        if (off < -50 || off > 50) { bad++; printf("FAILED: look %d is %lld ms off\n", i, off); }
    }
    // The same long after the last look.
    Sleep(1400);
    copy = got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (void *)0x7FFE0008, &copy, 8, &got) || got != 8 || copy < first) { bad++; printf("FAILED: ReadProcessMemory: %lu, %llx\n", GetLastError(), copy); }
    interrupt_time();
    // While somebody reads, they go on from one read to the next.
    ULONGLONG last = interrupt_time(), most = 0;
    for (DWORD end = GetTickCount() + 2500; (LONG)(end - GetTickCount()) > 0;) { ULONGLONG t = interrupt_time(); if (t < last) { bad++; printf("FAILED: back in time\n"); break; } if (t - last > most) most = t - last; last = t; }
    if (most > 1000000) { bad++; printf("FAILED: they stood still for %llu ms\n", most / 10000); }
    Sleep(1400);
    ULONGLONG before = processor();
    Sleep(4000);
    ULONGLONG took = processor() - before;
    printf("asleep for 4 s: %llu us of processor\n", took);
    if (took > 5000) { bad++; printf("FAILED: that is too much\n"); }
    return bad;
}
