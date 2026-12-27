// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// The Mac's screens, which iOS doesn't have: ios/stubs.c says that there is none.
#include <stddef.h>
#include <stdint.h>
typedef uint32_t CGDirectDisplayID;
CGDirectDisplayID CGMainDisplayID(void);
size_t CGDisplayPixelsWide(CGDirectDisplayID), CGDisplayPixelsHigh(CGDirectDisplayID);
