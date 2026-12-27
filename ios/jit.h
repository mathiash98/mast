// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// Memory for translated code, which iOS lets an app run only once a debugger has been attached to it. StikDebug, an app
// that is one for the others on its device, then answers a breakpoint of ours with the memory: see ios/jit.c.

// Whether a debugger is or was attached.
int mast_ios_debugged(void);
// Asks for the memory, once, and lets the debugger go. 0: there is some, and the program is translated. Else why not, and it is
// interpreted: 1 no debugger, 2 it didn't answer, 3 the memory can't be written, 4 what is written there can't run, 5 the
// processor lacks what the translated code needs.
int mast_ios_get_jit(void);
// How many megabytes of it the translator can have.
unsigned mast_ios_code_budget(void);
// How many of its accesses across 16 bytes the translated code has met, each of which got code of its own.
unsigned mast_ios_crossings(void);
