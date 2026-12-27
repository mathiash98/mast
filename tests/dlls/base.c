// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// What user.dll and refuses.dll need: it is there before them and goes after them.
#include <windows.h>
#include <stdio.h>
static int up;
__declspec(dllexport) int base_up(void) { return up; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID p) {
    if (reason == DLL_PROCESS_ATTACH) up = 1;
    if (reason == DLL_PROCESS_DETACH) { up = 0; printf("  base goes\n"); fflush(stdout); }
    return TRUE;
}
