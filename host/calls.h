// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What host/calls.c offers host/bridge.c and host/bridge-narrow.c, see there.
#pragma once
#include "host/bridge-parts.h"

// What a native function may do to a Direct3D 11 context: Native.call.
enum {
    CALL_FORGETS,                   // who knows; all functions but those that are known
    CALL_KEEPS,                     // nothing
    CALL_DROPS,                     // it may change all that is set
    CALL_CUTS,                      // it sets outputs, and what the shaders and the input stage read from may go
    CALL_GUARDS,                    // SetMultithreadProtected
    CALL_BUFFERS = 8,               // the constant buffers of a kind of shader change, and 8 is of the first of six kinds
    CALL_SETS = 16,                 // the setters that calls.s has, by the order there
};
#ifdef MAST_IOS
static inline uint8_t calls_kind(const char *module, const char *name) { (void)module, (void)name; return CALL_KEEPS; }
static inline void calls_ahead(void) {}
static inline size_t calls_before_stub(uint8_t *to, const Native *n) { (void)to, (void)n; return 0; }
static inline uint8_t *calls_room(const Native *n) { (void)n; return NULL; }
#else
#define CALL_MOST 128
typedef struct Crossing {
    uint32_t what, turn, start, count;
    uint64_t values[CALL_MOST];
    uint32_t more[16 * 6 + 2];
} Crossing;
extern int calls_on;                // whether there is a context whose settings are known
extern int calls_sleep[];
// Whether calls_begin and calls_end have to be there for a call.
static inline int calls_matter(uint8_t call) {
    if (call == CALL_KEEPS) return 0;
    if (call < CALL_SETS) return 1;
    int left = __atomic_load_n(&calls_sleep[call - CALL_SETS], __ATOMIC_RELAXED);
    if (!left) return 1;
    __atomic_store_n(&calls_sleep[call - CALL_SETS], left - 1, __ATOMIC_RELAXED);
    return 0;
}
uint8_t calls_kind(const char *module, const char *name);
// The room that the next function needs, without any lock held.
void calls_ahead(void);
// Writes what stands before a setter's stub, and gives its size, which is 0 for all other functions. Without `to` it only gives the size.
size_t calls_before_stub(uint8_t *to, const Native *n);
// A piece of the program's memory for code, 16 bytes longer than what stands before this function's stub, or NULL. A lock is held, always the same.
uint8_t *calls_room(const Native *n);
// Around a call of a function that isn't CALL_KEEPS: `arguments` are the program's first six.
void calls_begin(Crossing *c, const Native *n, const uint64_t *arguments);
void calls_end(Crossing *c, const uint64_t *arguments);
#endif
