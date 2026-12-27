// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// memory.c: what processes share of an image is each one's own once it writes there, and what memory that a program gives back still is.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Large enough that the image is shared, with pointers, which are moved with the image.
static char filled[600000] = {1, 2, 3};
static char *places[2000] = {filled, filled + 1, filled + 599999};
static const char fixed[300000] = {9};
static int wrong;
static void is(const char *what, int good) { if (!good) { printf("wrong: %s\n", what); wrong++; } }

static int whole(void) {
    if (filled[0] != 1 || filled[1] != 2 || filled[2] != 3 || fixed[0] != 9 || places[0] != filled || places[2] != filled + 599999) return 0;
    for (int i = 3; i < 600000; i++) if (filled[i]) return 0;
    return 1;
}
static HANDLE begin(const char *how, HANDLE *process) {
    char name[MAX_PATH], line[MAX_PATH + 64];
    GetModuleFileNameA(0, name, sizeof name);
    sprintf(line, "\"%s\" %s", name, how);
    STARTUPINFOA s = {sizeof s};
    PROCESS_INFORMATION p;
    if (!CreateProcessA(name, line, 0, 0, TRUE, 0, 0, 0, &s, &p)) return 0;
    CloseHandle(p.hThread);
    return *process = p.hProcess;
}
static int all(const char *p, size_t n, char v) { for (size_t i = 0; i < n; i++) if (p[i] != v) return 0; return 1; }

int main(int n, char **v) {
    typedef DWORD (WINAPI *Discard)(void *, SIZE_T);
    typedef DWORD (WINAPI *Offer)(void *, SIZE_T, int);
    HMODULE k = GetModuleHandleA("kernel32.dll");
    is("the image as the file has it", whole());
    if (n == 2) { puts("here"); fflush(stdout); Sleep(atoi(v[1])); return 0; }
    if (n > 2) {
        // A child: it writes all over its own, tells so, and looks again once the others have, too.
        HANDLE ready = OpenSemaphoreA(SEMAPHORE_ALL_ACCESS, 0, "memory.ready"), go = OpenEventA(SYNCHRONIZE, 0, "memory.go");
        char mine = v[2][0];
        memset(filled, mine, sizeof filled);
        places[5] = &mine;
        ReleaseSemaphore(ready, 1, 0);
        is("told to go on", !WaitForSingleObject(go, 20000));
        is("a child's own", all(filled, sizeof filled, mine) && places[5] == &mine);
        return wrong;
    }
    HANDLE ready = CreateSemaphoreA(0, 0, 9, "memory.ready"), go = CreateEventA(0, TRUE, FALSE, "memory.go"), child[3];
    for (int i = 0; i < 3; i++) { char how[16]; sprintf(how, "child %c", 'a' + i); is("a child starts", begin(how, &child[i]) != 0); }
    for (int i = 0; i < 3; i++) is("a child is ready", !WaitForSingleObject(ready, 20000));
    is("nothing of the children's here", whole());
    // One that starts now has none of it either.
    SetEvent(go);
    HANDLE late;
    is("a late child starts", begin("child z", &late) != 0);
    for (int i = 0; i < 4; i++) { DWORD code = 99; HANDLE p = i < 3 ? child[i] : late; WaitForSingleObject(p, 20000); GetExitCodeProcess(p, &code); is("a child's answer", code == 0); }
    DWORD was;
    is("constants can be made writable", VirtualProtect((void *)fixed, 4096, PAGE_READWRITE, &was) && (*(volatile char *)fixed = 8, *(volatile char *)fixed == 8));

    // Memory that is given back.
    Discard discard = (Discard)(void *)GetProcAddress(k, "DiscardVirtualMemory");
    Offer offer = (Offer)(void *)GetProcAddress(k, "OfferVirtualMemory");
    Discard reclaim = (Discard)(void *)GetProcAddress(k, "ReclaimVirtualMemory");
    is("the functions are there", discard && offer && reclaim);
    if (discard && offer && reclaim) {
        char *m = VirtualAlloc(0, 1 << 20, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        memset(m, 7, 1 << 20);
        is("discard", discard(m + 0x40000, 0x40000) == ERROR_SUCCESS);
        is("what is around it stays", all(m, 0x40000, 7) && all(m + 0x80000, 0x80000, 7));
        memset(m + 0x40000, 5, 0x40000);
        is("it can be used again", all(m + 0x40000, 0x40000, 5) && all(m, 0x40000, 7) && all(m + 0x80000, 0x80000, 7));
        MEMORY_BASIC_INFORMATION q;
        VirtualQuery(m + 0x50000, &q, sizeof q);
        is("it is still committed", q.State == MEM_COMMIT && q.Protect == PAGE_READWRITE && q.BaseAddress == m + 0x50000 && q.RegionSize == 0xB0000);
        is("not half a page", discard(m + 1, 4096) == ERROR_INVALID_PARAMETER);
        DWORD given = offer(m, 0x10000, 4), back = reclaim(m, 0x10000);
        is("offered and taken back", given == ERROR_SUCCESS && (back == ERROR_SUCCESS ? all(m, 0x10000, 7) : back == ERROR_BUSY));
        VirtualFree(m, 0, MEM_RELEASE);
        is("not what is free", discard(m, 4096) != ERROR_SUCCESS);
    }
    printf("memory: %d wrong\n", wrong);
    return wrong;
}
