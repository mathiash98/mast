// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What host/tape.c uses of Core Foundation, declared after Apple's documentation, so that ios/build.sh needs no SDK of Apple's.
#include <stdint.h>
typedef unsigned char Boolean;
typedef uint8_t UInt8;
typedef uint16_t UniChar;
typedef long CFIndex;
typedef const void *CFTypeRef, *CFAllocatorRef;
typedef const struct __CFString *CFStringRef;
typedef struct __CFString *CFMutableStringRef;
typedef const struct __CFData *CFDataRef;
typedef const struct __CFArray *CFArrayRef;
typedef const struct __CFDictionary *CFDictionaryRef;
typedef struct { CFIndex location, length; } CFRange;
typedef CFIndex CFStringNormalizationForm;
static inline CFRange CFRangeMake(CFIndex location, CFIndex length) { return (CFRange){location, length}; }
void CFRelease(CFTypeRef);
CFIndex CFDataGetLength(CFDataRef);
const UInt8 *CFDataGetBytePtr(CFDataRef);
CFIndex CFArrayGetCount(CFArrayRef);
const void *CFArrayGetValueAtIndex(CFArrayRef, CFIndex);
CFMutableStringRef CFStringCreateMutable(CFAllocatorRef, CFIndex most);
void CFStringAppendCharacters(CFMutableStringRef, const UniChar *, CFIndex);
void CFStringNormalize(CFMutableStringRef, CFStringNormalizationForm);
CFIndex CFStringGetLength(CFStringRef);
void CFStringGetCharacters(CFStringRef, CFRange, UniChar *);
