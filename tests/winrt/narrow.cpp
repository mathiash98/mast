// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/winrt/narrow.cpp: what only a 32-bit program can get wrong: after each call the stack is where it was, whatever the arguments
// were, and nothing is written past the 4 bytes of a pointer. run.sh builds it for 32-bit alone.
#include "winrt.h"

// Calls a method with the values as they are pushed, and says by how much the stack is off afterwards.
template <int N> static HRESULT pushed(void *o, int slot, const DWORD (&v)[N], int *off) {
    HRESULT r; DWORD saved, after; void *f = (*(void ***)o)[slot];
    __asm__ volatile(
        "movl %%esp, %%edi\n\t" "movl %[n], %%ecx\n\t" "1: decl %%ecx\n\t" "js 2f\n\t" "pushl (%[v],%%ecx,4)\n\t" "jmp 1b\n\t"
        "2: pushl %[o]\n\t" "call *%[f]\n\t" "movl %%esp, %%ecx\n\t" "movl %%edi, %%esp\n\t"
        : "=a"(r), "=&D"(saved), "=&c"(after) : [n] "2"(N), [v] "b"(v), [o] "S"(o), [f] "0"(f) : "edx", "memory", "cc");
    *off = (int)(after - saved);
    return r;
}
#define PUSHED(o, slot, ...) do { const DWORD v_[] = { __VA_ARGS__ }; int off_ = -1; OK(pushed(o, slot, v_, &off_)); IS(off_, 0); } while (0)
static DWORD at(const void *p) { return (DWORD)(ULONG_PTR)p; }

static void test_stack() {
    P writer; OK(make(L"Windows.Storage.Streams.DataWriter", writer));
    GUID g = FACTORY; DWORD w[4]; memcpy(w, &g, 16);
    struct { DWORD got, guard; } one = { 0, 0x12345678 };
    PUSHED(writer, 11, 7);                          // WriteByte
    PUSHED(writer, 12, 4, at(w));                   // WriteBytes
    PUSHED(writer, 16, w[0], w[1], w[2], w[3]);     // WriteGuid
    PUSHED(writer, 19, 1, 2);                       // WriteInt64
    PUSHED(writer, 23, 0x3F800000);                 // WriteSingle: 1
    PUSHED(writer, 24, 0, 0x40000000);              // WriteDouble: 2
    PUSHED(writer, 6, at(&one.got)); IS(one.got, 1 + 4 + 16 + 8 + 4 + 8);
    PUSHED(writer, 31, at(&one.got)); IS(one.guard, 0x12345678); CHECK(one.got);
    void *buffer = (void *)(ULONG_PTR)one.got;
    P reader, readers; OK(factory(L"Windows.Storage.Streams.DataReader", I_READERS, readers));
    PUSHED(readers, 6, at(buffer), at(&one.got)); IS(one.guard, 0x12345678); reader.p = (void *)(ULONG_PTR)one.got;
    unsigned char b[21]; PUSHED(reader, 14, sizeof b, at(b)); IS(b[0], 7); CHECK(!memcmp(b + 13, &g.Data4, 8)); IS(b[5] << 24 | b[6] << 16 | b[7] << 8 | b[8], g.Data1);   // the largest byte first, as ByteOrder says
    release(buffer);
    // One that takes nothing.
    P set; OK(make(L"Windows.Foundation.Collections.PropertySet", set)); P map; OK(map.ask(set, MAP_OBJECT));
    int off; OK(pushed<1>(map, 7, { at(&one.got) }, &off)); IS(off, 0);
}
static void test_queue() {
    // The options are three words on the stack.
    struct Options { DWORD size; int thread, apartment; } options = { 12, 7, 0 };
    auto f = (HRESULT (WINAPI *)(Options, void **))(void *)GetProcAddress(LoadLibraryW(L"coremessaging.dll"), "CreateDispatcherQueueController"); CHECK(f);
    if (f) for (int i = 0; i < 1000; i++) { void *c = (void *)1; if (SUCCEEDED(f(options, &c)) || c) { fail("CreateDispatcherQueueController", __LINE__, i); break; } }
}

static const Test tests[] = { { "stack", test_stack }, { "queue", test_queue } };
MAIN_RT(tests)
