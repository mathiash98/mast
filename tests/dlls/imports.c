// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// A program that imports the function that leads on to another DLL.
#include <stdio.h>
__declspec(dllimport) int near_f(void);
int main(void) { int n = near_f(); printf("  imported: %d\n", n); return n != 1077; }
