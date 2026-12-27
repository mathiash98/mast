// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What host/tape.c uses of the Security framework, declared after Apple's documentation. The two about the Mac's own lists of
// certificates are not on iOS: ios/stubs.c has them.
#include <CoreFoundation/CoreFoundation.h>
typedef const struct __SecCertificate *SecCertificateRef;
typedef uint32_t SecTrustSettingsDomain;
int32_t SecTrustCopyAnchorCertificates(CFArrayRef *);
int32_t SecTrustSettingsCopyCertificates(SecTrustSettingsDomain, CFArrayRef *);
CFDataRef SecCertificateCopyData(SecCertificateRef);
