// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// A variable of each thread in an image's own TLS directory, which GCC doesn't make by itself. MinGW's start-up code has the directory.
extern unsigned _tls_index;
extern char _tls_start;
__attribute__((section(".tls$"))) int each = 77;
static int *mine(void) {
#ifdef _WIN64
    char **all = (char **)__readgsqword(0x58);
#else
    char **all = (char **)__readfsdword(0x2C);
#endif
    return (int *)(all[_tls_index] + ((char *)&each - &_tls_start));
}
