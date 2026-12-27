// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// A program that imports the function that leads on to another DLL.
#include <windows.h>
#include <stdio.h>
__declspec(dllimport) int near_f(void);
int main(void) {
    int n = near_f();
    printf("  imported: %d\n", n); 
    // It stays, however often it is freed.
    for (int i = 0; i < 3; i++) FreeLibrary(GetModuleHandleA("near.dll"));
    printf("  freed: %d %d\n", GetModuleHandleA("near.dll") != NULL, near_f());
    return n != 1077;
}
