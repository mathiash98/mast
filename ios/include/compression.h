// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What host/tape.c and host/readers.c pack with, of Apple's libcompression, in Mast's own words.
#include <stddef.h>
#include <stdint.h>
typedef enum { COMPRESSION_LZ4 = 0x100, COMPRESSION_ZLIB = 0x205 } compression_algorithm;
size_t compression_encode_buffer(uint8_t *to, size_t room, const uint8_t *from, size_t size, void *work, compression_algorithm how);
size_t compression_decode_buffer(uint8_t *to, size_t room, const uint8_t *from, size_t size, void *work, compression_algorithm how);
