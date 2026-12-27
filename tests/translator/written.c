// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// written.exe: starts itself suspended, writes other code over a function of the new process, and lets it go. The
// new process runs what was written, also if there is a kept translation of what its file has.

#include <stdio.h>
#include <string.h>
#include <windows.h>

__declspec(dllexport) __attribute__((noinline, aligned(16))) int answer(void) { __asm__ volatile("nop; nop; nop; nop; nop; nop; nop; nop"); return 1; }

int main(int argc, char **argv) {
    if (argc > 1) return answer();
    char path[MAX_PATH], line[MAX_PATH + 8];
    GetModuleFileNameA(NULL, path, MAX_PATH);
    snprintf(line, sizeof line, "\"%s\" x", path);
    for (int patched = 0; patched < 2; patched++) {
        STARTUPINFOA start = { sizeof start };
        PROCESS_INFORMATION p;
        if (!CreateProcessA(path, line, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &start, &p)) { printf("no process: %lu\n", GetLastError()); return 1; }
        // mov eax, 42; ret. The image lies at the same place in both.
        static const unsigned char other[] = { 0xB8, 42, 0, 0, 0, 0xC3 };
        SIZE_T done = 0;
        if (patched && (!WriteProcessMemory(p.hProcess, (void *)answer, other, sizeof other, &done) || done != sizeof other)) printf("not written: %lu\n", GetLastError());
        ResumeThread(p.hThread);
        WaitForSingleObject(p.hProcess, INFINITE);
        DWORD code = 0;
        GetExitCodeProcess(p.hProcess, &code);
        printf("%s: %lu\n", patched ? "written" : "as its file has it", code);
        CloseHandle(p.hThread);
        CloseHandle(p.hProcess);
    }
    return 0;
}
