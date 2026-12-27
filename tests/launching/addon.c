// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/launching/addon.c: a game that needs OpenAL (-DGAME), its installer (-DINSTALLER), and the DLL that it installs. The installer
// writes a line beside itself each time it runs. With a file `fail` beside it, it ends with 5 and installs nothing.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#ifdef GAME
__declspec(dllimport) int alGetError(void);
#ifdef LAUNCHER
int WINAPI WinMain(HINSTANCE me, HINSTANCE x, LPSTR line, int show) {
    STARTUPINFOA s = {sizeof s};
    PROCESS_INFORMATION p;
    char program[MAX_PATH];
    GetModuleFileNameA(NULL, program, sizeof program);
    strcpy(strrchr(program, '\\'), "\\game.exe");
    if (!CreateProcessA(program, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &s, &p)) return 9;
    WaitForSingleObject(p.hProcess, 20000);
    return 0;
}
#else
#ifdef OLDER
// Of Visual C++ 2008's library alone.
__declspec(dllimport) void _Nothing(void);
void *volatile used = (void *)_Nothing;
#endif
int WINAPI WinMain(HINSTANCE me, HINSTANCE x, LPSTR line, int show) { return alGetError(); }
#endif
#elif defined INSTALLER
int WINAPI WinMain(HINSTANCE me, HINSTANCE x, LPSTR line, int show) {
    char at[MAX_PATH], other[MAX_PATH + 16];
    GetModuleFileNameA(NULL, at, sizeof at);
    *strrchr(at, '\\') = 0;
    snprintf(other, sizeof other, "%s\\runs.txt", at);
    FILE *f = fopen(other, "a");
    if (f) { fprintf(f, "[%s]\n", line); fclose(f); }
    snprintf(other, sizeof other, "%s\\fail", at);
    if (GetFileAttributesA(other) != INVALID_FILE_ATTRIBUTES) return 5;
    snprintf(other, sizeof other, "%s\\payload.bin", at);
    return CopyFileA(other, "C:\\Windows\\System32\\OpenAL32.dll", FALSE) ? 3010 : 6;
}
#else
__declspec(dllexport) int alGetError(void) { return 0; }
#endif
