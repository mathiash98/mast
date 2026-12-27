// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What host/tape.c asks of Apple's libutil for a terminal. iOS's headers have none of it: ios/stubs.c does.
struct termios;
struct winsize;
int openpty(int *main, int *other, char *name, struct termios *settings, struct winsize *size);
