// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The DLL that near.dll leads on to: whether it has started, and whether it has its thread's variable.
#include <windows.h>
#include "tls.h"
static int up;
__declspec(dllexport) int far_f(void) { return up * 1000 + *mine(); }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID p) { if (reason == DLL_PROCESS_ATTACH) up = 1; return TRUE; }
