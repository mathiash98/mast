// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// main CONTAINER RESOURCES PROGRAM [ARGUMENTS]: runs one program with ios/entry.c, in place of an app. Its exit code is this one's,
// and how it ran goes to standard error.

#include "ios/ios.h"
#include "ios/jit.h"

#include <stdio.h>

int main(int count, char **arguments) {
    if (count < 4) return 2;
    int status = 0, error = mast_ios_run(arguments[1], arguments[2], arguments[3], count - 4, (const char *const *)arguments + 4, &status);
    if (error) { fprintf(stderr, "main: error %d\n", error); return 125; }
    int why = mast_ios_get_jit();
    if (why) fprintf(stderr, "main: interpreted, %d in ios/jit.h\n", why);
    else fprintf(stderr, "main: translated, %u accesses across 16 bytes\n", mast_ios_crossings());
    return status;
}
