// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// It needs base.dll as long as it is there. REFUSES makes the one that doesn't start.
#include <windows.h>
#include <stdio.h>
__declspec(dllimport) int base_up(void);
#ifdef REFUSES
#define NAME "refuses"
#else
#define NAME "user"
#endif
__declspec(dllexport) int user_f(void) { return base_up(); }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID p) {
    if (reason == DLL_PROCESS_ATTACH || reason == DLL_PROCESS_DETACH) { printf("  " NAME " %s, base %d\n", reason ? "starts" : "goes", base_up()); fflush(stdout); }
#ifdef REFUSES
    return FALSE;
#else
    return TRUE;
#endif
}
