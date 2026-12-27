// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// Runs a console program and waits until it ends: 0, and its exit code in *status. The container is a folder that can
// be written, and the resources are the folder that ios/build.sh makes. What the program prints goes to descriptor 1.
// Another number is an error of the system's: 12 (ENOMEM) if iOS has no room for a program's memory, 22 (EINVAL) for more
// than 57 arguments, and 16 (EBUSY) after the first program, as an app can run one of them until it is opened again.
int mast_ios_run(const char *container, const char *resources, const char *program, int more, const char *const *arguments, int *status);
// Whether the program is translated, if iOS lets it, which it is at first: see ios/jit.h.
void mast_ios_translate(int on);
