// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/processes/listed.c: every process that EnumProcesses lists has a file by its number alone, NtQuerySystemInformation's class 88, or
// is System, which nobody may open. psutil goes through them so, and launchers find out by it whether their game runs.
// And a list of modules without a place for it fails, and is no fault. The exit code is how many checks failed.

#include <windows.h>
#include <psapi.h>
#include <stdio.h>

typedef struct { HANDLE number; USHORT length, room; WCHAR *text; } File;
static int failed;
#define CHECK(x) ((x) ? (void)0 : (void)(printf("FAIL line %d: %s (last error %lu)\n", __LINE__, #x, GetLastError()), failed++))
static LONG (NTAPI *query)(ULONG, void *, ULONG, ULONG *);

// The status, and the path in `text`.
static LONG file_of(DWORD number, WCHAR *text, USHORT room, File *f) {
    ULONG got = 0;
    f->number = (HANDLE)(ULONG_PTR)number, f->length = 0, f->room = room, f->text = text;
    return query(88, f, sizeof *f, &got);
}

int main(int argc, char **argv) {
    (void)argv;
    if (argc > 1) { Sleep(20000); return 0; }
    query = (void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQuerySystemInformation");
    WCHAR text[600], own[600], here[MAX_PATH], drive[3] = L"C:", device[200];
    char line[MAX_PATH + 20];
    STARTUPINFOA start = {sizeof start};
    PROCESS_INFORMATION child;
    File f;
    GetModuleFileNameA(NULL, line + 1, MAX_PATH), line[0] = '"', strcat(line, "\" wait");
    CHECK(CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &start, &child));
    GetModuleFileNameW(NULL, here, MAX_PATH), drive[0] = here[0];
    CHECK(QueryDosDeviceW(drive, device, 200)), lstrcpyW(own, device), lstrcatW(own, here + 2);

    CHECK(file_of(GetCurrentProcessId(), text, sizeof text, &f) == 0 && f.length == 2 * lstrlenW(own) && !lstrcmpiW(text, own));
    CHECK(file_of(child.dwProcessId, text, sizeof text, &f) == 0 && !lstrcmpiW(text, own));
    // Too little room: what is needed, and then it does.
    CHECK(file_of(child.dwProcessId, text, 8, &f) == (LONG)0xC0000004 && f.room == 2 * lstrlenW(own) + 2);
    CHECK(file_of(child.dwProcessId, text, f.room, &f) == 0 && f.length == f.room - 2);
    CHECK(file_of(0x7FFF000, text, sizeof text, &f) == (LONG)0xC000000B), CHECK(query(88, &f, sizeof f - 4, NULL) == (LONG)0xC0000004);
    CHECK(file_of(4, text, sizeof text, &f) == 0 && f.length == 0 && f.text == NULL);
    SetLastError(0);
    CHECK(!OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 4) && GetLastError() == ERROR_ACCESS_DENIED);
    CHECK(!OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0) && GetLastError() == ERROR_INVALID_PARAMETER);

    DWORD all[1024], size;
    int seen = 0;
    CHECK(EnumProcesses(all, sizeof all, &size));
    for (DWORD i = 0; i < size / 4; i++) if (all[i]) { CHECK(file_of(all[i], text, sizeof text, &f) == 0); seen += all[i] == child.dwProcessId || all[i] == GetCurrentProcessId(); }
    CHECK(seen == 2);
    HMODULE list[200];
    CHECK(EnumProcessModulesEx(GetCurrentProcess(), list, sizeof list, &size, LIST_MODULES_ALL) && size >= 3 * sizeof *list && list[0] == GetModuleHandleA(NULL));
    SetLastError(0);
    CHECK(!EnumProcessModulesEx(GetCurrentProcess(), NULL, 4000, NULL, 2) && GetLastError() == ERROR_NOACCESS), SetLastError(0);
    CHECK(!EnumProcessModules(GetCurrentProcess(), NULL, 4000, &size) && GetLastError() == ERROR_NOACCESS), SetLastError(0);
    CHECK(!EnumProcessModules(child.hProcess, list, sizeof list, NULL) && GetLastError());
    CHECK(EnumProcessModules(GetCurrentProcess(), NULL, 0, &size) && size >= 3 * sizeof *list);
    TerminateProcess(child.hProcess, 0), WaitForSingleObject(child.hProcess, 5000);
    printf("processes listed with their files: %d failed\n", failed);
    return failed;
}
