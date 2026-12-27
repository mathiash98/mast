// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What host/tape.c uses of the Security framework, declared after Apple's documentation.
#include <CoreFoundation/CoreFoundation.h>
typedef int32_t OSStatus;
typedef const struct __SecCertificate *SecCertificateRef;
CFDataRef SecCertificateCopyData(SecCertificateRef);
