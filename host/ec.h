// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What a thread's records have for ARM64EC code, see ec.s. `runtime/src/state.rt` has some of the same offsets.
#pragma once

// THREAD_ARM in every thread of an x86-64 program that has ARM64EC code.
#define ARM_MIXED 2

// THREAD_ARM_HOW there, while RIP is in ARM64EC code. At a boundary: x86-64 code called what is at RIP, or returned to it.
#define EC_BOUNDARY 0
// All of the registers count but x16 and x17.
#define EC_READY 1
// All of them.
#define EC_WHOLE 2
// ARM64EC code calls what is at RIP, and that is to return to E_RETURN. RIP can be of either kind.
#define EC_CALLS 3
// Mast calls a part of an ARM64EC function, such as the block of a `__finally`, which no x86-64 code calls and so has no thunk.
#define EC_PART 4

// Where the TEB has the thread's records, behind what each heap keeps there: an x86-64 program has three such, see runtime/src/heap.rt,
// and the last of them lies where host/arm.h has these for an ARM64 program.
#define EC_TEB_THREAD 0x1FF8

// The host's stack pointer while such code runs, whether it runs, and whether the thread was made ready.
#define E_HOST 0x1180
#define E_RUNS 0x1188
#define E_READY 0x1190
// The syndrome of an exception.
#define E_WHAT 0x1198
#define E_RETURN 0x11A0
#define E_FPCR 0x11A8
#define E_FPSR 0x11B0
// The last access that was refused, three words, which only the runtime uses.
#define E_LAST 0x11B8
// 0x11D0 is the runtime's too. The address of an instruction that writes to the page that it is in, which can't be both at once, if the
// thread goes on with one. And where it is to go on after such a one, which runs somewhere else.
#define E_ONE 0x11D8
#define E_BACK 0x11E0

// The x87 registers, which carry the registers that x86-64 hasn't got.
#define X87_AT(n) (0x220 + 16 * (n))

#ifndef __ASSEMBLER__
#include <signal.h>
// Whether a signal was about ARM64EC code, and what follows from it is done.
int mast_ec_signal(int number, siginfo_t *info, void *context);
// The helper that calls, and where it goes on for a function that native code called.
extern char mast_ec_call[];
void mast_ec_from_native(void);
#endif
