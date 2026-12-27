// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Where the translator of cpu/ puts its code on iOS, and how that code keeps x86's order of memory.
//
// The Mac has MAP_JIT and iOS doesn't. With a debugger attached, iOS runs memory that the debugger asked for in the
// app's place; from iOS 26 on, on processors with Apple's newer protection of code, only that. Such memory can't be
// written where it runs, so it is mapped a second time to be written. The translator knows the first place alone:
// ios/tools/order.py sends every store of its own through mast_ios_code_*, which know the second.
//
// The Mac also gives a thread x86's order of memory, and iOS doesn't. mast_ios_order makes the loads of the guest's
// memory LDAPR and its stores STLR, as the interpreter has them here. These want their bytes within 16 aligned ones.
// Where they aren't, the processor faults, and that one instruction is from then on a branch to a plain access with
// a barrier. The loads and stores of vector registers have no such form before newer processors and stay plain: those
// after a load of a general register stay after it, and those before a store of one before it, which is what
// programs use to hand memory over. Two vector accesses, or a store and then one of a vector, may change places. Pushes and
// pops stay plain too.
#include <mach/mach.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/sysctl.h>
#include <sys/ucontext.h>
#include <unistd.h>
#include "jit.h"

extern int csops(pid_t pid, unsigned what, void *to, size_t size);
extern void sys_icache_invalidate(void *at, size_t size);

// The debugger writes every page of it, so all of it counts as the app's memory from the start: a program that fills it goes on,
// by dropping its oldest code.
enum { SIZE = 64 << 20, ASIDE = 1 << 20 };
// Where the code runs, and how far from there it is written.
static uint64_t code, other;
// What is aside, at the end: accesses across 16 bytes, 4 words each.
static _Atomic uint64_t aside;
static _Atomic unsigned crossings;
static int answer = -1;

int mast_ios_debugged(void) {
    uint32_t flags = 0;
    return !csops(getpid(), 0, &flags, sizeof flags) && flags & 0x10000000; // CS_DEBUGGED
}
unsigned mast_ios_crossings(void) { return crossings; }
unsigned mast_ios_code_budget(void) { return (SIZE - ASIDE) >> 20; }

static uint64_t writable(uint64_t at) { return code && at - code < SIZE ? at + other : at; }

// What order.py has in the translator's own places.
void mast_ios_code_word(uint64_t at, uint64_t word) { __atomic_store_n((uint32_t *)writable(at), (uint32_t)word, __ATOMIC_RELAXED); }
void mast_ios_code_quad(uint64_t at, uint64_t value) { __atomic_store_n((uint64_t *)writable(at), value, __ATOMIC_RELAXED); }

enum { AT = 9, T3 = 14 }; // of cpu/src/translate.rt: the registers with addresses of the guest's
// The registers that have the guest's own, whose address an access may have with an offset, see T::access there.
static int guests(unsigned r) { return r <= 3 || r == 8 || r == 10 || r == 11 || (r >= 19 && r <= 27); }
// A load or store of general registers, from an offset of up to 4095 times its size, or of 9 bits.
static int scaled(uint64_t word) { return (word & 0x3F000000) == 0x39000000; }
static int unscaled(uint64_t word) { return (word & 0x3F200C00) == 0x38000000; }
// One at the sum of two registers.
static int summed(uint64_t word) { return (word & 0x3F200C00) == 0x38200800; }
static uint64_t offset(uint64_t word) { return (word >> 10 & 0xFFF) << (word >> 30); }
uint64_t mast_ios_order(uint64_t word) {
    unsigned from = word >> 5 & 31;
    int own = guests(from);
    if (!(scaled(word) && (own || ((from == AT || from == T3) && !offset(word)))) && !(unscaled(word) && own)) return word;
    uint64_t rest = (word & 0xC0000000) | (word & 0x3FF), what = word & 0x00C00000, at = scaled(word) ? offset(word) << 12 : word & 0x001FF000;
    if (scaled(word) && offset(word) > 255) return word;      // mast_ios_folded lets none through
    if (!at && !what) return rest | 0x089FFC00;               // stlr
    if (!at && what == 0x00400000) return rest | 0x38BFC000;  // ldapr
    return rest | 0x19000000 | what | at;                     // stlur, ldapur and ldapurs
}
// What T::access would put for an access and the sum before it, or 0 to have both. Those in x86's order have offsets of 9 bits
// only, and none is at the sum of two registers. One below 0 stays a sum too: QEMU 8.2 takes it for one above, and the code that
// the tests run is to be the code that a device runs.
uint64_t mast_ios_folded(uint64_t word) {
    return summed(word) || (scaled(word) && offset(word) > 255) || (unscaled(word) && word >> 20 & 1) ? 0 : word;
}

// The processor's fault at one of those across 16 bytes.
static struct sigaction before;
static void crossing(int number, siginfo_t *about, void *context) {
    uint64_t pc = ((ucontext_t *)context)->uc_mcontext->__ss.__pc;
    if (code && pc - code < SIZE && !(pc & 3)) {
        uint32_t word = *(volatile uint32_t *)pc, plain = 0;
        uint32_t rest = word & 0xC00003FF;
        if ((word & 0x3FFFFC00) == 0x089FFC00) plain = rest | 0x39000000;
        else if ((word & 0x3FFFFC00) == 0x38BFC000) plain = rest | 0x39400000;
        else if ((word & 0x3F200C00) == 0x19000000) plain = rest | 0x38000000 | (word & 0x00DFF000);
        // Another thread has changed it since: the instruction is a branch now.
        else if ((word & 0xFC000000) == 0x14000000) return;
        if (plain) {
            int store = !(plain & 0x00C00000);
            uint64_t to = atomic_fetch_add(&aside, 16);
            if (to + 16 <= code + SIZE) {
                mast_ios_code_word(to, store ? 0xD5033BBF : plain);     // dmb ish
                mast_ios_code_word(to + 4, store ? plain : 0xD50339BF); // dmb ishld
                mast_ios_code_word(to + 8, 0x14000000 | ((pc + 4 - (to + 8)) >> 2 & 0x3FFFFFF));
                sys_icache_invalidate((void *)to, 12);
                mast_ios_code_word(pc, 0x14000000 | ((to - pc) >> 2 & 0x3FFFFFF));
                atomic_fetch_add(&crossings, 1);
            } else mast_ios_code_word(pc, plain);
            sys_icache_invalidate((void *)pc, 4);
            return;
        }
    }
    // Not ours: it happens again, without this.
    sigaction(number, &before, 0);
}

// StikDebug's breakpoint: x16 is what is wanted. Nobody there: `skipped` goes on after it, with x0 as 0.
__attribute__((naked, noinline)) static uint64_t ask(uint64_t at, uint64_t size, uint64_t what) {
    __asm__("mov x16, x2\n brk #0xf00d\n ret");
}
static void skipped(int number, siginfo_t *about, void *context) {
    ucontext_t *c = context;
    if (*(uint32_t *)c->uc_mcontext->__ss.__pc != 0xD43E01A0) { signal(number, SIG_DFL); return; }
    c->uc_mcontext->__ss.__x[0] = 0;
    c->uc_mcontext->__ss.__pc += 4;
}

static int has(const char *name) {
    uint64_t v = 0;
    size_t size = sizeof v;
    return !sysctlbyname(name, &v, &size, 0, 0) && v;
}
static int get(void) {
    if (!has("hw.optional.arm.FEAT_LRCPC2") || !has("hw.optional.arm.FEAT_LSE2")) return 5;
    if (!mast_ios_debugged()) return 1;
    struct sigaction ours = {.sa_sigaction = skipped, .sa_flags = SA_SIGINFO}, old;
    sigaction(SIGTRAP, &ours, &old);
    uint64_t place = ask(0, SIZE, 1);
    if (place) ask(0, 0, 0);
    sigaction(SIGTRAP, &old, 0);
    if (!place) return 2;
    vm_address_t second = 0;
    vm_prot_t now, most;
    if (vm_remap(mach_task_self(), &second, SIZE, 0, VM_FLAGS_ANYWHERE, mach_task_self(), place, 0, &now, &most, VM_INHERIT_NONE)
        || vm_protect(mach_task_self(), second, SIZE, 0, VM_PROT_READ | VM_PROT_WRITE)) return 3;
    // mov w0, #42; ret
    static const uint32_t test[] = {0x52800540, 0xD65F03C0};
    memcpy((void *)second, test, sizeof test);
    sys_icache_invalidate((void *)place, sizeof test);
    if (memcmp((void *)place, test, sizeof test) || ((int (*)(void))place)() != 42) return 4;
    ours = (struct sigaction){.sa_sigaction = crossing, .sa_flags = SA_SIGINFO | SA_RESTART};
    sigaction(SIGBUS, &ours, &before);
    code = place;
    other = second - place;
    return 0;
}
int mast_ios_get_jit(void) {
    // Without a debugger, or if it went before it gave anything, it can be asked again later.
    if (answer < 0 || answer == 1 || answer == 2) answer = get();
    return answer;
}

// In the place of cpu/host.s's, see there.
void *x86_host_jit_memory(uint64_t size) {
    if (!code || size > SIZE - ASIDE) return MAP_FAILED;
    aside = code + SIZE - ASIDE;
    return (void *)code;
}
void x86_host_writable(uint64_t on) {}
void x86_host_flush(void *at, size_t size) { sys_icache_invalidate(at, size); }
void *x86_host_copy(void *to, const void *from, size_t size) { memcpy((void *)writable((uint64_t)to), from, size); return to; }
