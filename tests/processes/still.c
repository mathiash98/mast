// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/processes/still.c: NtSuspendProcess and NtResumeProcess stop all threads of another process and let them go on, also of one that
// was started suspended, and RtlNtStatusToDosErrorNoTeb. psutil, which many Python programs have, doesn't load without the three.
// The exit code is how many checks failed.

#include <windows.h>
#include <stdio.h>

typedef LONG (NTAPI *Stop)(HANDLE);
typedef ULONG (NTAPI *Error)(LONG);
static int failed;
#define CHECK(x) ((x) ? (void)0 : (void)(printf("FAIL line %d: %s\n", __LINE__, #x), failed++))
#define NAME "Local\\mast-still"

static volatile LONG *counts;
static DWORD WINAPI counting(void *n) { for (;;) { InterlockedIncrement(&counts[(INT_PTR)n]); if ((INT_PTR)n) Sleep(1); } return 0; }

static BOOL goes_on(int n) { LONG was = counts[n]; for (int i = 0; i < 500; i++) { if (counts[n] != was) return TRUE; Sleep(10); } return FALSE; }
static BOOL stands(void) { Sleep(100); LONG a = counts[0], b = counts[1]; Sleep(300); return a == counts[0] && b == counts[1]; }

int main(int argc, char **argv) {
    HANDLE m = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, NAME);
    counts = MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (argc > 1) { CreateThread(NULL, 0, counting, (void *)1, 0, NULL); counting(0); }
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    Stop suspend = (Stop)(void *)GetProcAddress(nt, "NtSuspendProcess"), resume = (Stop)(void *)GetProcAddress(nt, "NtResumeProcess");
    Error error = (Error)(void *)GetProcAddress(nt, "RtlNtStatusToDosErrorNoTeb");
    CHECK(suspend && resume && error);
    if (failed) return failed;
    CHECK(error(0) == 0), CHECK(error((LONG)0xC0000034) == ERROR_FILE_NOT_FOUND), CHECK(error((LONG)0xC0000022) == ERROR_ACCESS_DENIED);
    CHECK(suspend((HANDLE)0x7FF0) == (LONG)0xC0000008), CHECK(resume((HANDLE)0x7FF0) == (LONG)0xC0000008);

    char own[MAX_PATH], line[MAX_PATH + 16];
    GetModuleFileNameA(NULL, own, sizeof own);
    snprintf(line, sizeof line, "\"%s\" child", own);
    STARTUPINFOA start = {sizeof start};
    PROCESS_INFORMATION is;
    if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &start, &is)) return 99;
    CHECK(stands() && counts[0] == 0);
    CHECK(resume(is.hProcess) == 0), CHECK(goes_on(0)), CHECK(goes_on(1));
    CHECK(suspend(is.hProcess) == 0), CHECK(stands());
    // Twice stopped is let go twice.
    CHECK(suspend(is.hProcess) == 0), CHECK(resume(is.hProcess) == 0), CHECK(stands());
    CHECK(resume(is.hProcess) == 0), CHECK(goes_on(0)), CHECK(goes_on(1));
    // One thread more counts for itself.
    CHECK(SuspendThread(is.hThread) == 0), CHECK(suspend(is.hProcess) == 0), CHECK(ResumeThread(is.hThread) == 2), CHECK(stands());
    CHECK(resume(is.hProcess) == 0), CHECK(goes_on(0)), CHECK(goes_on(1));
    // One that stands still can be ended.
    CHECK(suspend(is.hProcess) == 0), CHECK(TerminateProcess(is.hProcess, 7)), CHECK(WaitForSingleObject(is.hProcess, 10000) == WAIT_OBJECT_0);
    DWORD code = 0;
    CHECK(GetExitCodeProcess(is.hProcess, &code) && code == 7), CHECK(suspend(is.hProcess) == (LONG)0xC000010A);
    printf("a process stopped as a whole: %d failed\n", failed);
    return failed;
}
