// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Runs the very machine code of the iOS build on arm64 Linux, or on any Linux under qemu-aarch64, without a Mac or an
// iPhone: it loads a Mach-O program, binds what it imports to functions with the C library of iOS's constants and
// structures, and goes to its main. Memory follows iOS's rules where the tests need them: pages of 16 KB.
// It says nothing about iOS itself: its kernel, its limits of memory, its signing.
//
//   aarch64-linux-gnu-gcc -O1 -w -rdynamic run.c -o run -lm -ldl && qemu-aarch64 -L /usr/aarch64-linux-gnu run PROGRAM [ARGUMENTS]
//
// RUN_DEBUGGER=there: a debugger answers, see `debugger`. RUN_LOUD=1: says what the program asks for.

#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define PAGE 0x3FFFull
static int loud;
#define SAY(...) do { if (loud) fprintf(stderr, __VA_ARGS__); } while (0)

// Error numbers that differ.
static int number(int e) {
    switch (e) {
    case EAGAIN: return 35; case EINPROGRESS: return 36; case ENOTSUP: return 45; case ELOOP: return 62;
    case ENAMETOOLONG: return 63; case ENOTEMPTY: return 66; case ENOSYS: return 78; case EOVERFLOW: return 84;
    case ENODATA: return 93; case ETIMEDOUT: return 60; case ECONNREFUSED: return 61; case EDEADLK: return 11;
    default: return e;
    }
}
static __thread int error;
int *d___error(void) { error = number(errno); return &error; }

static int folder(int fd) { return fd == -2 ? AT_FDCWD : fd; }
static int opening(int f) {
    int o = f & 3;
    if (f & 4) o |= O_NONBLOCK;
    if (f & 8) o |= O_APPEND;
    if (f & 0x100) o |= O_NOFOLLOW;
    if (f & 0x200) o |= O_CREAT;
    if (f & 0x400) o |= O_TRUNC;
    if (f & 0x800) o |= O_EXCL;
    if (f & 0x100000) o |= O_DIRECTORY;
    if (f & 0x1000000) o |= O_CLOEXEC;
    return o;
}
// What C passes after `...` is on the stack on Apple's systems, after eight registers.
int d_open(const char *path, int flags, long a, long b, long c, long d, long e, long f, long mode) {
    int r = open(path, opening(flags), mode);
    SAY("open %s %x = %d\n", path, flags, r);
    return r;
}
int d_openat(int fd, const char *path, int flags, long a, long b, long c, long d, long e, long mode) {
    int r = openat(folder(fd), path, opening(flags), mode);
    SAY("openat %d %s %x = %d\n", fd, path, flags, r);
    return r;
}
int d_fcntl(int fd, int what, long a, long b, long c, long d, long e, long f, long given) {
    SAY("fcntl %d %d\n", fd, what);
    if (what == 50) { // F_GETPATH
        char name[64];
        snprintf(name, sizeof name, "/proc/self/fd/%d", fd);
        ssize_t n = readlink(name, (char *)given, 1023);
        if (n < 0) return -1;
        ((char *)given)[n] = 0;
        return 0;
    }
    if (what == 4) return fcntl(fd, F_SETFL, opening((int)given));
    if (what >= 1 && what <= 3) return fcntl(fd, what, given);
    if (what == 67) return fcntl(fd, F_DUPFD_CLOEXEC, given);
    errno = EINVAL;
    return -1;
}
int d_ioctl(int fd, unsigned long what) { errno = ENOTTY; return -1; }
// The arguments after the named ones, as a list of glibc's that has none in registers.
static va_list from_stack(void *at) {
    va_list list;
    memset(&list, 0, sizeof list);
    list.__stack = at;
    return list;
}
int d_snprintf(char *to, size_t room, const char *format, long a, long b, long c, long d, long e, long first) { return vsnprintf(to, room, format, from_stack(&first)); }
int d_fprintf(FILE *to, const char *format, long a, long b, long c, long d, long e, long f, long first) { return vfprintf(to, format, from_stack(&first)); }
void *d_dlsym(void *from, const char *name) { return 0; }
FILE *d___stdinp, *d___stdoutp, *d___stderrp;

struct stat_darwin {
    int32_t dev; uint16_t mode, links; uint64_t ino; uint32_t uid, gid; int32_t rdev, pad;
    struct timespec a, m, c, b; int64_t size, blocks; int32_t block; uint32_t flags, gen, spare; int64_t more[2];
};
static int give(int r, struct stat *s, struct stat_darwin *t) {
    if (r) return r;
    memset(t, 0, sizeof *t);
    *t = (struct stat_darwin){.dev = s->st_dev, .mode = s->st_mode, .links = s->st_nlink, .ino = s->st_ino, .uid = s->st_uid,
        .gid = s->st_gid, .a = s->st_atim, .m = s->st_mtim, .c = s->st_ctim, .b = s->st_ctim, .size = s->st_size,
        .blocks = s->st_blocks, .block = 4096};
    return 0;
}
int d_fstat(int fd, struct stat_darwin *t) { struct stat s; return give(fstat(fd, &s), &s, t); }
int d_fstatat(int fd, const char *path, struct stat_darwin *t, int flags) {
    struct stat s;
    int r = give(fstatat(folder(fd), path, &s, flags & 0x20 ? AT_SYMLINK_NOFOLLOW : 0), &s, t);
    SAY("fstatat %d %s = %d\n", fd, path, r);
    return r;
}
int d_unlinkat(int fd, const char *path, int flags) { return unlinkat(folder(fd), path, flags & 0x80 ? AT_REMOVEDIR : 0); }
int d_linkat(int from, const char *a, int to, const char *b, int flags) { return linkat(folder(from), a, folder(to), b, flags & 0x40 ? AT_SYMLINK_FOLLOW : 0); }
int d_fchflags(int fd, int flags) { return 0; }
int d_fstatfs(int fd, void *to) {
    struct statfs s;
    if (fstatfs(fd, &s)) return -1;
    memset(to, 0, 2168);
    uint32_t *sizes = to;
    uint64_t *counts = to;
    sizes[0] = sizes[1] = (uint32_t)s.f_bsize;
    counts[1] = s.f_blocks; counts[2] = s.f_bfree; counts[3] = s.f_bavail; counts[4] = s.f_files; counts[5] = s.f_ffree;
    return 0;
}
struct dirent_darwin { uint64_t ino, seek; uint16_t size, length; uint8_t kind; char name[1024]; };
void *d_readdir(DIR *d) {
    static __thread struct dirent_darwin out;
    struct dirent *e = readdir(d);
    if (!e) return 0;
    out.ino = e->d_ino; out.kind = e->d_type; out.length = strlen(e->d_name); out.size = sizeof out;
    strcpy(out.name, e->d_name);
    return &out;
}

void *d_mmap(void *at, size_t size, int protection, int flags, int fd, long offset) {
    int f = flags & 0x13;
    if (flags & 0x40) f |= MAP_NORESERVE;
    if (flags & 0x1000) f |= MAP_ANONYMOUS;
    // iOS refuses these: a place or an offset that isn't at a page of its own, code that can be written.
    if ((flags & 0x10 && (uint64_t)at & PAGE) || offset & PAGE || protection & 4) {
        fprintf(stderr, "run: iOS wouldn't do mmap %p %zx %d %x\n", at, size, protection, flags);
        errno = EINVAL;
        return MAP_FAILED;
    }
    // Linux gives places at 4 KB.
    if (!(flags & 0x10)) {
        size_t whole = (size + PAGE) & ~PAGE;
        char *p = mmap(at, whole + PAGE + 1, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (p == MAP_FAILED) return p;
        at = (void *)(((uint64_t)p + PAGE) & ~PAGE);
        f |= MAP_FIXED;
    }
    void *r = mmap(at, size, protection, f, fd, offset);
    SAY("mmap %p %zx %d %x = %p\n", at, size, protection, flags, r);
    return r;
}
int d_mprotect(void *at, size_t size, int protection) {
    if ((uint64_t)at & PAGE) { fprintf(stderr, "run: iOS wouldn't do mprotect %p %zx\n", at, size); errno = EINVAL; return -1; }
    return mprotect(at, (size + PAGE) & ~PAGE, protection);
}
int d_msync(void *at, size_t size, int flags) { return msync(at, size, MS_SYNC); }
void d_sys_icache_invalidate(void *at, size_t size) { __builtin___clear_cache(at, (char *)at + size); }

static int lacks(const char *what) { SAY("no %s\n", what); errno = ENOENT; return -1; }
int d_sysctlbyname(const char *name, void *to, size_t *size, void *from, size_t n) {
    uint64_t v;
    if (!strcmp(name, "hw.memsize")) v = 8ull << 30;
    else if (strstr(name, "cpu")) v = 6;
    else if (strstr(name, "FEAT_")) v = 1;
    else return lacks(name);
    if (to) memcpy(to, &v, *size < 8 ? *size : 8);
    return 0;
}
void d_memset_pattern16(void *to, const void *from, size_t n) { for (size_t i = 0; i < n; i++) ((char *)to)[i] = ((const char *)from)[i & 15]; }
void d_arc4random_buf(void *to, size_t size) { while (size) { ssize_t n = getrandom(to, size, 0); to = (char *)to + n; size -= n; } }
uint64_t d_clock_gettime_nsec_np(int id) {
    struct timespec t;
    clock_gettime(id == 0 ? CLOCK_REALTIME : id == 16 ? CLOCK_THREAD_CPUTIME_ID : id == 12 ? CLOCK_PROCESS_CPUTIME_ID : CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000ull + t.tv_nsec;
}
uint64_t d_mach_absolute_time(void) { return d_clock_gettime_nsec_np(8); }
int d_mach_timebase_info(uint32_t *to) { to[0] = to[1] = 1; return 0; }
int d_pthread_set_qos_class_self_np(unsigned class, int less) { return 0; }

// Locks. Apple's have a mark where glibc's have zeros.
static void *ready(void *lock) { uint64_t *p = lock; if (*p == 0x32AAABA7 || *p == 0x3CB0B1BB) *p = 0; return lock; }
int d_pthread_mutex_lock(void *m) { return pthread_mutex_lock(ready(m)); }
int d_pthread_mutex_unlock(void *m) { return pthread_mutex_unlock(ready(m)); }
int d_pthread_cond_wait(void *c, void *m) { return pthread_cond_wait(ready(c), ready(m)); }
int d_pthread_cond_timedwait_relative_np(void *c, void *m, const struct timespec *left) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += left->tv_sec;
    if ((t.tv_nsec += left->tv_nsec) >= 1000000000) { t.tv_nsec -= 1000000000; t.tv_sec++; }
    return pthread_cond_timedwait(ready(c), ready(m), &t) ? 60 : 0;
}
int d_pthread_cond_signal(void *c) { return pthread_cond_signal(ready(c)); }
int d_pthread_once(uint64_t *once, void (*f)(void)) {
    static pthread_mutex_t lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
    pthread_mutex_lock(&lock);
    if (once[0] != 1) { once[0] = 1; f(); }
    pthread_mutex_unlock(&lock);
    return 0;
}
int d_pthread_cond_broadcast(void *c) { return pthread_cond_broadcast(ready(c)); }
int d_pthread_attr_setdetachstate(void *a, int state) { return pthread_attr_setdetachstate(a, state == 2 ? PTHREAD_CREATE_DETACHED : PTHREAD_CREATE_JOINABLE); }
int d_pthread_setname_np(const char *name) { return 0; }
uint32_t d_pthread_mach_thread_np(void *t) { return 0x103; }
// How long a thread ran, and in which state: nothing, and running.
int d_thread_info(uint32_t thread, int what, int32_t *to, uint32_t *count) { memset(to, 0, *count * 4); if (*count > 6) to[6] = 1; return 0; }
void d_os_unfair_lock_lock(uint32_t *l) { while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE)) sched_yield(); }
void d_os_unfair_lock_lock_with_flags(uint32_t *l, uint32_t flags) { d_os_unfair_lock_lock(l); }
bool d_os_unfair_lock_trylock(uint32_t *l) { return !__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE); }
void d_os_unfair_lock_unlock(uint32_t *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }

// Waiting for a word of memory to change.
int d_os_sync_wait_on_address_with_timeout(void *at, uint64_t value, size_t size, uint32_t flags, uint32_t clock, uint64_t ns) {
    uint64_t now = size == 8 ? *(volatile uint64_t *)at : *(volatile uint32_t *)at;
    if (now != (size == 8 ? value : (uint32_t)value)) return 0;
    struct timespec t = {ns / 1000000000, ns % 1000000000};
    long r = syscall(SYS_futex, at, FUTEX_WAIT, (uint32_t)value, ns ? &t : 0, 0, 0);
    return r && errno != EAGAIN ? -1 : 0;
}
int d_os_sync_wait_on_address(void *at, uint64_t value, size_t size, uint32_t flags) { return d_os_sync_wait_on_address_with_timeout(at, value, size, flags, 0, 0); }
static int wake(void *at, int most) {
    if (syscall(SYS_futex, at, FUTEX_WAKE, most, 0, 0, 0) > 0) return 0;
    errno = ENOENT;
    return -1;
}
int d_os_sync_wake_by_address_any(void *at, size_t size, uint32_t flags) { return wake(at, 1); }
int d_os_sync_wake_by_address_all(void *at, size_t size, uint32_t flags) { return wake(at, 0x7FFFFFFF); }

// Signals whose numbers differ.
static int signal_number(int n) { return n == 31 ? SIGUSR2 : n == 30 ? SIGUSR1 : n == 10 ? SIGBUS : n; }
void *d_signal(int n, void *what) { return signal(signal_number(n), what); }
// Handlers get where the thread is as iOS gives it, and may change its registers.
struct action_darwin { void *what; uint32_t mask; int flags; };
static struct action_darwin actions[32];
struct thread_darwin { uint64_t far, more, x[33]; uint32_t cpsr, pad; };
struct context_darwin { uint32_t on, mask; void *stack; uint64_t size, flags; void *next; uint64_t bytes; struct thread_darwin *thread; };
static int debugger(ucontext_t *c);
static void handle(int number, siginfo_t *about, void *context) {
    ucontext_t *c = context;
    if (number == SIGTRAP && debugger(c)) return;
    struct action_darwin *a = &actions[number == SIGBUS ? 10 : number];
    if (!a->what) { signal(number, SIG_DFL); return; }
    struct thread_darwin t = {.far = c->uc_mcontext.fault_address};
    memcpy(t.x, c->uc_mcontext.regs, 31 * 8);
    t.x[31] = c->uc_mcontext.sp; t.x[32] = c->uc_mcontext.pc;
    struct context_darwin d = {.thread = &t, .bytes = sizeof t};
    struct { int number, error, code, pid, uid, status; void *at; uint64_t more[8]; } i = {.number = number, .at = about->si_addr};
    ((void (*)(int, void *, void *))a->what)(number == SIGBUS ? 10 : number, &i, &d);
    memcpy(c->uc_mcontext.regs, t.x, 31 * 8);
    c->uc_mcontext.pc = t.x[32];
}
static void handle_with_us(int n) {
    struct sigaction a = {.sa_sigaction = handle, .sa_flags = SA_SIGINFO | SA_RESTART};
    sigaction(signal_number(n), &a, 0);
}
int d_sigaction(int n, const struct action_darwin *new, struct action_darwin *old) {
    struct action_darwin was = actions[n];
    if (new) { actions[n] = *new; handle_with_us(n); }
    if (old) *old = was;
    return 0;
}

// StikDebug, if RUN_DEBUGGER is set: it answers ios/jit.c's breakpoints. What it gives runs and can't be written.
// RUN_DEBUGGER=gone is one that was attached and isn't any more.
static int code_file = -1, attached;
static uint64_t code_at;
int d_csops(int pid, unsigned what, uint32_t *to, size_t size) { *to = getenv("RUN_DEBUGGER") ? 0x10000000 : 0; return 0; }
static int debugger(ucontext_t *c) {
    if (!attached || *(uint32_t *)c->uc_mcontext.pc != 0xD43E01A0) return 0;
    unsigned long long *x = c->uc_mcontext.regs;
    if (x[16] == 0) attached = 0;
    else if (x[16] == 1 && !x[0] && code_file < 0) {
        code_file = memfd_create("code", 0);
        if (ftruncate(code_file, x[1])) abort();
        char *p = mmap(0, x[1] + PAGE + 1, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        p = (char *)(((uint64_t)p + PAGE) & ~PAGE);
        code_at = x[0] = (uint64_t)mmap(p, x[1], PROT_READ | PROT_EXEC, MAP_SHARED | MAP_FIXED, code_file, 0);
    }
    c->uc_mcontext.pc += 4;
    return 1;
}
uint32_t d_mach_task_self_ = 0x203;
int d_vm_remap(uint32_t task, uint64_t *to, uint64_t size, uint64_t mask, int flags, uint32_t from, uint64_t at, int copy, int *now, int *most, int inherit) {
    if (at != code_at) return 3;
    char *p = d_mmap(0, size, PROT_READ, 0x1002, -1, 0);
    if (p == MAP_FAILED || mmap(p, size, PROT_READ, MAP_SHARED | MAP_FIXED, code_file, 0) == MAP_FAILED) return 3;
    *to = (uint64_t)p;
    return 0;
}
int d_vm_protect(uint32_t task, uint64_t at, uint64_t size, int most, int protection) { return mprotect((void *)at, size, protection) ? 2 : 0; }


// A variable of each thread's own: Apple's compiler asks the function at the start of its record, which keeps all registers but x0.
static uint8_t *own_first;
static size_t own_size;
__attribute__((used)) uint64_t own_variable(const uint64_t *record) {
    static __thread uint8_t *mine;
    if (!mine) { mine = calloc(1, own_size + 16); memcpy(mine, own_first, own_size); }
    return (uint64_t)mine + record[2];
}
__attribute__((naked)) static void own_variable_of(void) {
    __asm__("stp x29, x30, [sp, #-272]!\n stp x1, x2, [sp, #16]\n stp x3, x4, [sp, #32]\n stp x5, x6, [sp, #48]\n stp x7, x8, [sp, #64]\n"
        "stp x9, x10, [sp, #80]\n stp x11, x12, [sp, #96]\n stp x13, x14, [sp, #112]\n stp x15, x18, [sp, #128]\n"
        "stp q0, q1, [sp, #144]\n stp q2, q3, [sp, #176]\n stp q4, q5, [sp, #208]\n stp q6, q7, [sp, #240]\n bl own_variable\n"
        "ldp q0, q1, [sp, #144]\n ldp q2, q3, [sp, #176]\n ldp q4, q5, [sp, #208]\n ldp q6, q7, [sp, #240]\n"
        "ldp x1, x2, [sp, #16]\n ldp x3, x4, [sp, #32]\n ldp x5, x6, [sp, #48]\n ldp x7, x8, [sp, #64]\n"
        "ldp x9, x10, [sp, #80]\n ldp x11, x12, [sp, #96]\n ldp x13, x14, [sp, #112]\n ldp x15, x18, [sp, #128]\n"
        "ldp x29, x30, [sp], #272\n ret");
}

static const char *path_of;
int d__NSGetExecutablePath(char *to, uint32_t *size) { strcpy(to, path_of); return 0; }
void d__exit(int code) { fflush(0); _exit(code); }

// iOS has a byte for each 16 KB.
int d_mincore(char *at, size_t size, char *to) {
    unsigned char four[4];
    for (size_t i = 0; i < size; i += PAGE + 1) {
        if (mincore(at + i, PAGE + 1, four)) return -1;
        *to++ = (four[0] | four[1] | four[2] | four[3]) & 1;
    }
    return 0;
}

int d_pthread_cpu_number_np(size_t *to) { *to = (size_t)sched_getcpu(); return 0; }
// Only when a file was made is set by it, which Linux has no word for.
int d_fsetattrlist(int fd, void *list, void *from, size_t size, unsigned how) { return 0; }

// SHA-256, as FIPS 180-4 has it: the runtime tells programs apart by it.
static uint32_t turned(uint32_t v, int by) { return v >> by | v << (32 - by); }
static void sha_block(uint32_t *h, const uint8_t *from) {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
        0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
        0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
        0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
        0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
        0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64], s[8];
    for (int i = 0; i < 16; i++) { memcpy(&w[i], from + 4 * i, 4); w[i] = __builtin_bswap32(w[i]); }
    for (int i = 16; i < 64; i++) w[i] = w[i - 16] + w[i - 7] + (turned(w[i - 15], 7) ^ turned(w[i - 15], 18) ^ w[i - 15] >> 3) + (turned(w[i - 2], 17) ^ turned(w[i - 2], 19) ^ w[i - 2] >> 10);
    memcpy(s, h, sizeof s);
    for (int i = 0; i < 64; i++) {
        uint32_t a = s[7] + (turned(s[4], 6) ^ turned(s[4], 11) ^ turned(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i];
        uint32_t b = (turned(s[0], 2) ^ turned(s[0], 13) ^ turned(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        memmove(s + 1, s, 28);
        s[4] += a, s[0] = a + b;
    }
    for (int i = 0; i < 8; i++) h[i] += s[i];
}
uint8_t *d_CC_SHA256(const uint8_t *from, uint32_t size, uint8_t *to) {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}, left = size;
    uint8_t end[128] = {0};
    for (; left >= 64; left -= 64, from += 64) sha_block(h, from);
    memcpy(end, from, left);
    end[left] = 0x80;
    int blocks = left < 56 ? 1 : 2;
    uint64_t bits = __builtin_bswap64(8ull * size);
    memcpy(end + 64 * blocks - 8, &bits, 8);
    for (int i = 0; i < blocks; i++) sha_block(h, end + 64 * i);
    for (int i = 0; i < 8; i++) { h[i] = __builtin_bswap32(h[i]); memcpy(to + 4 * i, &h[i], 4); }
    return to;
}

// What nothing answers: it says its name, and the program ends.
static void nothing(const char *name) { fprintf(stderr, "run: %s was called, which the test hasn't\n", name); abort(); }
static void *trap(const char *name) {
    static uint32_t *room;
    static int left;
    if (left < 8) { room = mmap(0, 0x10000, 7, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); left = 0x4000; }
    uint32_t *at = room;
    uint64_t data[2] = {(uint64_t)name, (uint64_t)nothing};
    at[0] = 0x58000080; // ldr x0, at + 16
    at[1] = 0x580000B0; // ldr x16, at + 24
    at[2] = 0xD61F0200; // br x16
    at[3] = 0xD503201F;
    memcpy(at + 4, data, 16);
    __builtin___clear_cache((char *)at, (char *)(at + 8));
    room += 8; left -= 8;
    return at;
}
static void *find(const char *name) {
    char own[256];
    static uint64_t blank[64];
    snprintf(own, sizeof own, "d_%s", name + 1);
    void *p = dlsym(RTLD_DEFAULT, own);
    if (p) return p;
    if (!strcmp(name, "__tlv_bootstrap")) return own_variable_of;
    if (name[1] == 'k' && (name[2] == 'S' || name[2] == 'C')) return blank;
    if ((p = dlsym(RTLD_DEFAULT, name + 1))) return p;
    SAY("nothing for %s\n", name);
    return trap(name);
}

static uint64_t leb(const uint8_t **p) { uint64_t v = 0; int s = 0; do { v |= (uint64_t)(**p & 0x7F) << s; s += 7; } while (*(*p)++ & 0x80); return v; }
static int64_t sleb(const uint8_t **p) {
    int64_t v = 0; int s = 0; uint8_t b;
    do { b = *(*p)++; v |= (int64_t)(b & 0x7F) << s; s += 7; } while (b & 0x80);
    return b & 0x40 && s < 64 ? v | -(1ll << s) : v;
}
static uint64_t segments[16], slide;
static void bind(const uint8_t *p, const uint8_t *end, int lazy) {
    uint64_t at = 0; int64_t addend = 0; const char *name = 0; void *to = 0;
    while (p < end) {
        uint8_t op = *p & 0xF0, low = *p & 15; p++;
        #define PUT() (*(uint64_t *)at = (uint64_t)to + addend, at += 8)
        switch (op) {
        case 0x00: if (!lazy) return; break;
        case 0x10: case 0x30: case 0x50: break;
        case 0x20: leb(&p); break;
        case 0x40: name = (const char *)p; p += strlen(name) + 1; to = find(name); break;
        case 0x60: addend = sleb(&p); break;
        case 0x70: at = segments[low] + leb(&p); break;
        case 0x80: at += leb(&p); break;
        case 0x90: PUT(); break;
        case 0xA0: PUT(); at += leb(&p); break;
        case 0xB0: PUT(); at += 8 * low; break;
        case 0xC0: { uint64_t n = leb(&p), skip = leb(&p); while (n--) { PUT(); at += skip; } break; }
        default: fprintf(stderr, "run: bind %x\n", op); exit(2);
        }
    }
}
static void rebase(const uint8_t *p, const uint8_t *end) {
    uint64_t at = 0, n, skip;
    while (p < end) {
        uint8_t op = *p & 0xF0, low = *p & 15; p++; n = 0; skip = 0;
        switch (op) {
        case 0x00: return;
        case 0x10: break;
        case 0x20: at = segments[low] + leb(&p); break;
        case 0x30: at += leb(&p); break;
        case 0x40: at += 8 * low; break;
        case 0x50: n = low; break;
        case 0x60: n = leb(&p); break;
        case 0x70: n = 1; skip = leb(&p); break;
        case 0x80: n = leb(&p); skip = leb(&p); break;
        default: fprintf(stderr, "run: rebase %x\n", op); exit(2);
        }
        while (n--) { *(uint64_t *)at += slide; at += 8 + skip; }
    }
}

int main(int count, char **arguments) {
    if (count < 2) return 2;
    d___stdinp = stdin; d___stdoutp = stdout; d___stderrp = stderr;
    loud = getenv("RUN_LOUD") != 0;
    path_of = arguments[1];
    attached = getenv("RUN_DEBUGGER") && strcmp(getenv("RUN_DEBUGGER"), "gone");
    handle_with_us(SIGTRAP);
    int fd = open(arguments[1], O_RDONLY);
    struct stat s;
    if (fd < 0 || fstat(fd, &s)) { perror(arguments[1]); return 2; }
    const uint8_t *f = mmap(0, s.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    uint32_t commands = *(uint32_t *)(f + 16);
    if (*(uint32_t *)f != 0xFEEDFACF) return 2;
    // iOS puts programs above 4 GB; the slide keeps the usual place of Windows programs free or takes it.
    slide = getenv("RUN_SLIDE") ? strtoull(getenv("RUN_SLIDE"), 0, 16) : 0x4000000;
    uint64_t entry = 0, header = 0; const uint32_t *info = 0;
    const uint8_t *c = f + 32;
    int n = 0;
    for (uint32_t i = 0; i < commands; i++, c += *(uint32_t *)(c + 4)) {
        uint32_t what = *(uint32_t *)c;
        if (what == 0x19) {
            const uint64_t *g = (const uint64_t *)(c + 24);
            uint64_t at = g[0] + slide;
            segments[n++] = at;
            // The first values of each thread's own variables: section types 17 and 18, zeros.
            const uint8_t *section = c + 72;
            for (uint32_t k = *(uint32_t *)(c + 64); k--; section += 80) {
                uint8_t kind = section[64];
                if (kind != 17 && kind != 18) continue;
                uint64_t from = *(uint64_t *)(section + 32) + slide, till = from + *(uint64_t *)(section + 40);
                if (!own_first) own_first = (uint8_t *)from;
                own_size = till - (uint64_t)own_first;
            }
            if (!g[0]) continue; // __PAGEZERO
            if (!g[2]) header = at;
            uint64_t size = (g[1] + PAGE) & ~PAGE;
            if (mmap((void *)at, size, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void *)at) { perror("run: segment"); return 2; }
            memcpy((void *)at, f + g[2], g[3]);
            __builtin___clear_cache((char *)at, (char *)at + size);
        } else if (what == 0x80000022 || what == 0x22) info = (const uint32_t *)(c + 8);
        else if (what == 0x80000028) entry = *(uint64_t *)(c + 8);
        else if (what == 0x80000034) { fprintf(stderr, "run: link it with -no_fixup_chains\n"); return 2; }
    }
    if (info) {
        rebase(f + info[0], f + info[0] + info[1]);
        bind(f + info[2], f + info[2] + info[3], 0);
        bind(f + info[6], f + info[6] + info[7], 1);
    }
    int code = ((int (*)(int, char **, char **))(header + entry))(count - 1, arguments + 1, environ);
    fflush(0);
    return code;
}
