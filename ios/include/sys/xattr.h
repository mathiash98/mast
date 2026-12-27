// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// Extended attributes, as Apple's manual pages have them.
#include <sys/types.h>
ssize_t fgetxattr(int file, const char *name, void *to, size_t size, unsigned at, int options);
int fsetxattr(int file, const char *name, const void *from, size_t size, unsigned at, int options);
