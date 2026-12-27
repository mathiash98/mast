// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// It needs far.dll, which is there, and missing.dll, which isn't.
#include <windows.h>
__declspec(dllimport) int far_f(void);
__declspec(dllimport) int missing_f(void);
__declspec(dllexport) int broken_f(void) { return far_f() + missing_f(); }
