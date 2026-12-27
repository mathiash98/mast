// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Who gets a signal: a thread that waits for it when it is given, whatever the program does to the object the moment after. And what ends
// a wait besides: a port that closes, a timer that is stopped, a thread pool's group that goes.
//
// signals.exe HOW NAME: another process of this program's, see `part`.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("signals.c:%d: %s (last error %lu)\n", __LINE__, #x, GetLastError()); } } while (0)
enum { MOST = 8 };
static HANDLE object, other;
static volatile LONG ready, woke;

static HANDLE start(LPTHREAD_START_ROUTINE f, INT_PTR n) { return CreateThread(NULL, 65536, f, (void *)n, 0, NULL); }
// Until they sleep in their waits: Mast has no way to ask, so they get some time.
static void asleep(LONG n) { while (ready < n) Sleep(1); Sleep(20); }
static void ended(HANDLE *h, int n) {
    CHECK(WaitForMultipleObjects(n, h, TRUE, 20000) == WAIT_OBJECT_0);
    for (int i = 0; i < n; i++) CloseHandle(h[i]);
}
static DWORD WINAPI waits(void *time) {
    InterlockedIncrement(&ready);
    if (WaitForSingleObject(object, (DWORD)(INT_PTR)time) == WAIT_OBJECT_0) InterlockedIncrement(&woke);
    return 0;
}
static DWORD WINAPI waits_for_both(void *unused) {
    (void)unused;
    HANDLE both[2] = { object, other };
    InterlockedIncrement(&ready);
    if (WaitForMultipleObjects(2, both, TRUE, 2000) == WAIT_OBJECT_0) InterlockedIncrement(&woke);
    return 0;
}
enum { EACH, STEALS, BROADCAST, PULSE, COUNTS };
static int signalled(int how, BOOL manual, int threads) {
    HANDLE h[MOST];
    object = how == COUNTS ? CreateSemaphoreW(NULL, 0, 100, NULL) : CreateEventW(NULL, manual, FALSE, NULL);
    ready = woke = 0;
    for (int i = 0; i < threads; i++) h[i] = start(waits, 1000);
    asleep(threads);
    if (how == EACH) for (int i = 0; i < threads; i++) SetEvent(object);
    if (how == STEALS) { SetEvent(object); CHECK(WaitForSingleObject(object, 0) == WAIT_TIMEOUT); }
    if (how == BROADCAST) { SetEvent(object); ResetEvent(object); }
    if (how == PULSE) PulseEvent(object);
    if (how == COUNTS) { ReleaseSemaphore(object, threads, NULL); CHECK(WaitForSingleObject(object, 0) == WAIT_TIMEOUT); }
    ended(h, threads);
    CloseHandle(object);
    return woke;
}
static void signals(void) {
    for (int i = 0; i < 5; i++) {
        CHECK(signalled(EACH, FALSE, 2) == 2);
        CHECK(signalled(EACH, FALSE, MOST) == MOST);
        CHECK(signalled(STEALS, FALSE, 1) == 1);
        CHECK(signalled(BROADCAST, TRUE, 4) == 4);
        CHECK(signalled(PULSE, TRUE, 4) == 4);
        CHECK(signalled(PULSE, FALSE, 4) == 1);
        CHECK(signalled(COUNTS, FALSE, 4) == 4);
    }
    // A wait for all of them takes none before it can have all, and then all at once.
    object = CreateEventW(NULL, FALSE, FALSE, NULL);
    other = CreateSemaphoreW(NULL, 0, 1, NULL);
    ready = woke = 0;
    HANDLE h[2] = { start(waits_for_both, 0) };
    asleep(1);
    SetEvent(object);
    CHECK(WaitForSingleObject(object, 0) == WAIT_OBJECT_0 && !woke);
    SetEvent(object);
    ReleaseSemaphore(other, 1, NULL);
    CHECK(WaitForSingleObject(object, 0) == WAIT_TIMEOUT && WaitForSingleObject(other, 0) == WAIT_TIMEOUT);
    ended(h, 1);
    CHECK(woke == 1);
    CloseHandle(object); CloseHandle(other);
}

// A mutex wakes one thread at a time, and that one may have ended its wait otherwise by then: the next has to hear of it.
static void CALLBACK nothing(ULONG_PTR n) { (void)n; }
static DWORD WINAPI wants(void *time) {
    InterlockedIncrement(&ready);
    DWORD r = WaitForSingleObjectEx(object, (DWORD)(INT_PTR)time, TRUE);
    if (r == WAIT_OBJECT_0) { InterlockedIncrement(&woke); ReleaseMutex(object); }
    return r;
}
static void mutexes(void) {
    for (int i = 0; i < 20; i++) {
        HANDLE h[3];
        object = CreateMutexW(NULL, TRUE, NULL);
        ready = woke = 0;
        h[0] = start(wants, 20000);
        asleep(1);
        h[1] = start(wants, 20000); h[2] = start(wants, 20000);
        asleep(3);
        if (i & 1) { ReleaseMutex(object); QueueUserAPC(nothing, h[0], 0); } else { QueueUserAPC(nothing, h[0], 0); ReleaseMutex(object); }
        ended(h, 3);
        CHECK(woke >= 2);
        CloseHandle(object);
    }
}

static HANDLE port;
static volatile LONG packets, closed, wrong;
static DWORD WINAPI takes(void *unused) {
    (void)unused;
    DWORD n; ULONG_PTR key; OVERLAPPED *o = (void *)1;
    InterlockedIncrement(&ready);
    while (GetQueuedCompletionStatus(port, &n, &key, &o, 20000)) InterlockedIncrement(&packets);
    if (!o && GetLastError() == ERROR_ABANDONED_WAIT_0) InterlockedIncrement(&closed); else InterlockedIncrement(&wrong);
    return 0;
}
static DWORD WINAPI takes_many(void *unused) {
    (void)unused;
    OVERLAPPED_ENTRY e[4]; ULONG n;
    InterlockedIncrement(&ready);
    while (GetQueuedCompletionStatusEx(port, e, 4, &n, 20000, FALSE)) InterlockedExchangeAdd(&packets, n);
    if (GetLastError() == ERROR_ABANDONED_WAIT_0) InterlockedIncrement(&closed); else InterlockedIncrement(&wrong);
    return 0;
}
static DWORD WINAPI looks(void *unused) { (void)unused; InterlockedIncrement(&ready); if (WaitForSingleObject(port, 5000) == WAIT_OBJECT_0) InterlockedIncrement(&woke); return 0; }
static void ports(void) {
    for (int i = 0; i < 4; i++) {
        HANDLE h[MOST];
        port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
        ready = packets = closed = wrong = 0;
        for (int k = 0; k < MOST; k++) h[k] = start(k & 1 ? takes_many : takes, 0);
        asleep(MOST);
        // One that only looks at the port takes nothing from the others.
        woke = 0;
        HANDLE l = start(looks, 0);
        asleep(MOST + 1);
        for (int k = 0; k < 5000; k++) { CHECK(PostQueuedCompletionStatus(port, 0, 0, NULL)); if (k % 100 == 0) SwitchToThread(); if (!k) Sleep(5); }
        for (int k = 0; k < 5000 && packets != 5000; k++) Sleep(1);
        CHECK(packets == 5000);
        ended(&l, 1);
        Sleep(20);
        // Another handle keeps it open.
        HANDLE twin;
        CHECK(DuplicateHandle(GetCurrentProcess(), port, GetCurrentProcess(), &twin, 0, FALSE, DUPLICATE_SAME_ACCESS));
        CHECK(CloseHandle(port));
        Sleep(20);
        CHECK(!closed && !wrong);
        CHECK(CloseHandle(twin));
        ended(h, MOST);
        CHECK(closed == MOST && !wrong);
    }
}

static int runs;
static void CALLBACK timed(void *n, DWORD low, DWORD high) { (void)low; (void)high; runs += (int)(INT_PTR)n; }
static void timers(void) {
    HANDLE t = CreateWaitableTimerW(NULL, TRUE, NULL), never = CreateEventW(NULL, TRUE, FALSE, NULL);
    LARGE_INTEGER soon = { .QuadPart = -10000 };
    CHECK(SetWaitableTimer(t, &soon, 0, timed, (void *)1, FALSE));
    Sleep(20);
    CHECK(WaitForSingleObject(never, 1) == WAIT_TIMEOUT);
    CHECK(CancelWaitableTimer(t));
    CHECK(SleepEx(0, TRUE) == 0 && runs == 0);
    // Another one set in its place says only what that one was told.
    CHECK(SetWaitableTimer(t, &soon, 0, timed, (void *)1, FALSE));
    Sleep(20);
    CHECK(WaitForSingleObject(never, 1) == WAIT_TIMEOUT);
    CHECK(SetWaitableTimer(t, &soon, 0, timed, (void *)100, FALSE));
    Sleep(20);
    CHECK(SleepEx(100, TRUE) == WAIT_IO_COMPLETION && runs == 100);
    // One that is due over and over runs once for a thread that wasn't there to run it.
    runs = 0;
    CHECK(SetWaitableTimer(t, &soon, 1, timed, (void *)1, FALSE));
    for (int i = 0; i < 50; i++) WaitForSingleObject(never, 1);
    CHECK(SleepEx(0, TRUE) == WAIT_IO_COMPLETION && runs == 1);
    CHECK(SleepEx(1000, TRUE) == WAIT_IO_COMPLETION && runs >= 2);
    CHECK(CancelWaitableTimer(t));
    // It ends an alertable wait for something else.
    runs = 0;
    CHECK(SetWaitableTimer(t, &soon, 0, timed, (void *)1, FALSE));
    CHECK(WaitForSingleObjectEx(never, 5000, TRUE) == WAIT_IO_COMPLETION && runs == 1);
    CloseHandle(t);
    // And after it closed nothing of it is left.
    t = CreateWaitableTimerW(NULL, TRUE, NULL);
    CHECK(SetWaitableTimer(t, &soon, 0, timed, (void *)1, FALSE));
    Sleep(20);
    CHECK(WaitForSingleObject(never, 1) == WAIT_TIMEOUT);
    CloseHandle(t);
    runs = 0;
    CHECK(SleepEx(0, TRUE) == 0 && runs == 0);
    CloseHandle(never);
}

static volatile LONG called, cancelled;
static void CALLBACK brief(PTP_CALLBACK_INSTANCE i, void *n) { (void)i; InterlockedIncrement(&called); Sleep((DWORD)(INT_PTR)n); }
static void CALLBACK dropped(void *object, void *context) { (void)object; if (context == (void *)7) InterlockedIncrement(&cancelled); }
static void CALLBACK leaves(PTP_CALLBACK_INSTANCE i, void *c, PTP_WORK w) {
    (void)c;
    DisassociateCurrentThreadFromCallback(i);
    WaitForThreadpoolWorkCallbacks(w, FALSE);
    CloseThreadpoolWork(w);
    // What the pool had of it is somebody else's by now.
    void *p[16];
    for (int k = 0; k < 16; k++) { p[k] = malloc(168 + 8 * (k & 1)); memset(p[k], 0xA5, 168); }
    CallbackMayRunLong(i);
    InterlockedIncrement(&called);
    for (int k = 0; k < 16; k++) free(p[k]);
}
static void CALLBACK leaves_simple(PTP_CALLBACK_INSTANCE i, void *c) { (void)c; DisassociateCurrentThreadFromCallback(i); InterlockedIncrement(&called); }
static void pools(void) {
    TP_CALLBACK_ENVIRON e;
    for (int i = 0; i < 40; i++) {
        BOOL cancel = i & 1;
        PTP_POOL pool = CreateThreadpool(NULL);
        PTP_CLEANUP_GROUP group = CreateThreadpoolCleanupGroup();
        SetThreadpoolThreadMaximum(pool, 1 + i % 4);
        InitializeThreadpoolEnvironment(&e);
        SetThreadpoolCallbackPool(&e, pool);
        SetThreadpoolCallbackCleanupGroup(&e, group, dropped);
        called = cancelled = 0;
        for (int k = 0; k < 6; k++) CHECK(TrySubmitThreadpoolCallback(brief, (void *)(INT_PTR)(i % 3), &e));
        if (i % 4 > 1) Sleep(1);
        CloseThreadpoolCleanupGroupMembers(group, cancel, (void *)7);
        CHECK(called + cancelled == 6 && (cancel || called == 6));
        CloseThreadpoolCleanupGroup(group);
        CloseThreadpool(pool);
    }
    called = 0;
    InitializeThreadpoolEnvironment(&e);
    for (int i = 0; i < 100; i++) { PTP_WORK w = CreateThreadpoolWork(leaves, NULL, NULL); SubmitThreadpoolWork(w); CHECK(TrySubmitThreadpoolCallback(leaves_simple, NULL, NULL)); }
    for (int i = 0; i < 5000 && called != 200; i++) Sleep(1);
    CHECK(called == 200);
}

// The same semaphore twice in a wait for all.
static void twice(void) {
    HANDLE s = CreateSemaphoreW(NULL, 1, 10, NULL), h[2] = { s, s };
    LONG was = -1;
    CHECK(WaitForMultipleObjects(2, h, TRUE, 0) == WAIT_FAILED && GetLastError() == ERROR_INVALID_PARAMETER);
    CHECK(ReleaseSemaphore(s, 1, &was) && was == 1);
    CHECK(WaitForMultipleObjects(2, h, FALSE, 0) == WAIT_OBJECT_0);
    CloseHandle(s);
}

// Many handles open: the numbers are the lowest that are free, as before, and those of closed ones come again.
static void handles(void) {
    enum { N = 3000 };
    static HANDLE h[N];
    for (int i = 0; i < N; i++) h[i] = CreateEventW(NULL, FALSE, FALSE, NULL);
    HANDLE low = h[100], high = h[2000];
    CloseHandle(high); CloseHandle(low);
    h[100] = CreateEventW(NULL, FALSE, FALSE, NULL); h[2000] = CreateEventW(NULL, FALSE, FALSE, NULL);
    CHECK(h[100] == low && h[2000] == high);
    for (int i = 0; i < N; i++) { CHECK(h[i] != NULL); for (int k = i + 1; i % 500 == 0 && k < N; k++) CHECK(h[i] != h[k]); }
    for (int i = 0; i < N; i++) CHECK(CloseHandle(h[i]));
}

// Threads that sleep for other keys are none of this one's concern, and those of one key go on in the order they came.
static SRWLOCK lock = SRWLOCK_INIT;
static CONDITION_VARIABLE turn[4];
static int order[4][16], came[4], went[4];
static DWORD WINAPI in_order(void *me) {
    int n = (int)(INT_PTR)me, c = n % 4;
    AcquireSRWLockExclusive(&lock);
    order[c][came[c]++] = n;
    InterlockedIncrement(&ready);
    SleepConditionVariableSRW(&turn[c], &lock, INFINITE, 0);
    if (order[c][went[c]++] != n) wrong++;
    ReleaseSRWLockExclusive(&lock);
    return 0;
}
static volatile LONG shared, alone;
static DWORD WINAPI shares(void *me) {
    for (int i = 0; i < 3000; i++) {
        if (((INT_PTR)me + i) % 4) {
            AcquireSRWLockShared(&lock);
            InterlockedIncrement(&shared);
            if (alone) InterlockedIncrement(&wrong);
            if (i % 64 == 0) SwitchToThread();
            InterlockedDecrement(&shared);
            ReleaseSRWLockShared(&lock);
        } else {
            AcquireSRWLockExclusive(&lock);
            if (InterlockedIncrement(&alone) != 1 || shared) InterlockedIncrement(&wrong);
            if (i % 64 == 0) SwitchToThread();
            InterlockedDecrement(&alone);
            ReleaseSRWLockExclusive(&lock);
        }
    }
    return 0;
}
static void keys(void) {
    HANDLE h[16];
    ready = wrong = 0;
    for (int i = 0; i < 16; i++) h[i] = start(in_order, i);
    asleep(16);
    for (int i = 0; i < 16; i++) { WakeConditionVariable(&turn[i % 4]); Sleep(2); }
    ended(h, 16);
    CHECK(!wrong);
    for (int round = 0; round < 3; round++) {
        for (int i = 0; i < 8; i++) h[i] = start(shares, i);
        ended(h, 8);
        CHECK(!wrong && !lock.Ptr);
    }
}

// Two processes. One sets events that the other has too: `pulses` sets and resets at once, `busy` sets the same one over and over.
static HANDLE another(const char *how, const char *name) {
    char line[400], self[260];
    GetModuleFileNameA(NULL, self, sizeof self);
    sprintf(line, "\"%s\" %s %s", self, how, name);
    STARTUPINFOA si = { .cb = sizeof si }; PROCESS_INFORMATION pi;
    CHECK(CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi));
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
static int part(const char *how, const char *name) {
    HANDLE e = OpenEventA(EVENT_ALL_ACCESS, FALSE, name);
    if (!e) return 1;
    if (!strcmp(how, "pulses")) for (int i = 0; i < 20; i++) { Sleep(20); if (i & 1) PulseEvent(e); else { SetEvent(e); ResetEvent(e); } }
    else for (ULONGLONG end = GetTickCount64() + 500; GetTickCount64() < end; ) SetEvent(e);
    return 0;
}
static void across(void) {
    char name[64];
    sprintf(name, "mast-signals-%lu", GetCurrentProcessId());
    object = CreateEventA(NULL, TRUE, FALSE, name);
    ready = woke = 0;
    HANDLE h[4];
    for (int i = 0; i < 4; i++) h[i] = start(waits, 10000);
    asleep(4);
    HANDLE p = another("pulses", name);
    ended(h, 4);
    CHECK(woke == 4);
    ended(&p, 1);
    CloseHandle(object);
}
// What is set the whole time is set for a look that doesn't wait, though the other process has its lock at that moment.
static void looked_at(void) {
    char name[64];
    sprintf(name, "mast-looked-at-%lu", GetCurrentProcessId());
    HANDLE both[2] = { CreateEventA(NULL, TRUE, TRUE, name), CreateMutexA(NULL, FALSE, NULL) };
    int no = 0;
    HANDLE p = another("busy", name);
    while (WaitForSingleObject(p, 0) == WAIT_TIMEOUT) for (int i = 0; i < 200; i++) {
        if (WaitForSingleObject(both[0], 0) != WAIT_OBJECT_0) no++;
        if (WaitForMultipleObjects(2, both, TRUE, 0) != WAIT_OBJECT_0) no++; else ReleaseMutex(both[1]);
    }
    if (no) printf("%d looks said that it isn't set\n", no);
    CHECK(!no);
    CloseHandle(p); CloseHandle(both[0]); CloseHandle(both[1]);
}

// Eight threads on the same few objects, by calls that Mast does without its lock and by those that need it, while handles close and
// others come. What was put in must come out: each signal once, and a mutex keeps two numbers equal.
enum { WORKERS = 8, OBJECTS = 4 };
static HANDLE counts[OBJECTS], turns[OBJECTS], flags[OBJECTS];
static volatile LONG given[OBJECTS], got[OBJECTS], first[OBJECTS], second[OBJECTS], sets[OBJECTS], wakes[OBJECTS], bad;
static int rounds = 20000;
static unsigned any(unsigned *s) { *s = *s * 1664525 + 1013904223; return *s >> 8; }
static DWORD WINAPI crowd(void *me) {
    unsigned s = (unsigned)(INT_PTR)me * 7919 + 1;
    for (int i = 0; i < rounds; i++) {
        int k = any(&s) % OBJECTS, j = any(&s) % OBJECTS;
        LONG n = 1 + any(&s) % 3;
        switch (any(&s) % 11) {
        case 0: case 1: InterlockedExchangeAdd(&given[k], n); if (!ReleaseSemaphore(counts[k], n, i & 1 ? NULL : &n)) InterlockedIncrement(&bad); break;
        case 2: if (WaitForSingleObject(counts[k], 0) == WAIT_OBJECT_0) InterlockedIncrement(&got[k]); break;
        case 3: if (WaitForSingleObject(counts[k], 1) == WAIT_OBJECT_0) InterlockedIncrement(&got[k]); break;
        case 4: case 5: {
            // Once more by its owner, and a look at it by the others at any time.
            DWORD r = WaitForSingleObject(turns[k], i & 1 ? 0 : INFINITE);
            if (r == WAIT_TIMEOUT) break;
            if (r != WAIT_OBJECT_0) InterlockedIncrement(&bad);
            first[k]++;
            if (i & 2) { if (WaitForSingleObject(turns[k], 0) != WAIT_OBJECT_0) InterlockedIncrement(&bad); if (!ReleaseMutex(turns[k])) InterlockedIncrement(&bad); }
            second[k]++;
            if (first[k] != second[k]) InterlockedIncrement(&bad);
            if (!ReleaseMutex(turns[k])) InterlockedIncrement(&bad);
            break;
        }
        case 6: {
            HANDLE all[2] = { counts[k], turns[j] };
            if (WaitForMultipleObjects(2, all, TRUE, any(&s) % 2) != WAIT_OBJECT_0) break;
            InterlockedIncrement(&got[k]);
            first[j]++; second[j]++;
            if (first[j] != second[j]) InterlockedIncrement(&bad);
            if (!ReleaseMutex(turns[j])) InterlockedIncrement(&bad);
            break;
        }
        case 7: {
            DWORD r = WaitForMultipleObjects(OBJECTS, counts, FALSE, 0);
            if (r < OBJECTS) InterlockedIncrement(&got[r]);
            break;
        }
        case 8: InterlockedIncrement(&sets[k]); SetEvent(flags[k]); break;
        case 9: if (WaitForSingleObject(flags[k], any(&s) % 2) == WAIT_OBJECT_0) InterlockedIncrement(&wakes[k]); break;
        case 10: {
            // New ones get the place of those that closed.
            HANDLE e = CreateEventW(NULL, i & 1, FALSE, NULL), again, m = CreateSemaphoreW(NULL, 1, 2, NULL);
            if (WaitForSingleObject(e, 0) != WAIT_TIMEOUT || !SetEvent(e)) InterlockedIncrement(&bad);
            DuplicateHandle(GetCurrentProcess(), e, GetCurrentProcess(), &again, 0, FALSE, DUPLICATE_SAME_ACCESS);
            CloseHandle(e);
            if (WaitForSingleObject(again, 0) != WAIT_OBJECT_0 || WaitForSingleObject(again, 0) != (i & 1 ? WAIT_OBJECT_0 : WAIT_TIMEOUT)) InterlockedIncrement(&bad);
            if (!ResetEvent(again) || WaitForSingleObject(again, 0) != WAIT_TIMEOUT) InterlockedIncrement(&bad);
            if (ReleaseSemaphore(m, 2, NULL) || GetLastError() != ERROR_TOO_MANY_POSTS || !ReleaseSemaphore(m, 1, NULL)) InterlockedIncrement(&bad);
            if (SetEvent(m) || ReleaseMutex(again) || ReleaseSemaphore(again, 1, NULL)) InterlockedIncrement(&bad);
            CloseHandle(again); CloseHandle(m);
            break;
        }
        }
    }
    return 0;
}
// Two threads that wake each other by turns: a wake that is lost ends it.
static HANDLE ping, pong;
static DWORD WINAPI answers(void *unused) { (void)unused; for (int i = 0; i < rounds; i++) if (WaitForSingleObject(ping, 20000) || !SetEvent(pong)) { InterlockedIncrement(&bad); break; } return 0; }
static DWORD WINAPI keeps(void *m) { return WaitForSingleObject(m, INFINITE) || WaitForSingleObject(m, INFINITE); }
static void crowded(void) {
    HANDLE h[WORKERS];
    memset((void *)given, 0, sizeof given); memset((void *)got, 0, sizeof got); memset((void *)sets, 0, sizeof sets); memset((void *)wakes, 0, sizeof wakes);
    bad = 0;
    for (int i = 0; i < OBJECTS; i++) { counts[i] = CreateSemaphoreW(NULL, 0, 0x7FFFFFFF, NULL); turns[i] = CreateMutexW(NULL, FALSE, NULL); flags[i] = CreateEventW(NULL, FALSE, FALSE, NULL); }
    for (int i = 0; i < WORKERS; i++) h[i] = start(crowd, i);
    CHECK(WaitForMultipleObjects(WORKERS, h, TRUE, 100000) == WAIT_OBJECT_0);
    for (int i = 0; i < WORKERS; i++) CloseHandle(h[i]);
    CHECK(!bad);
    for (int i = 0; i < OBJECTS; i++) {
        while (WaitForSingleObject(counts[i], 0) == WAIT_OBJECT_0) got[i]++;
        CHECK(given[i] == got[i]);
        CHECK(first[i] == second[i]);
        CHECK(wakes[i] <= sets[i] && wakes[i] > 0);
        CHECK(WaitForSingleObject(turns[i], 0) == WAIT_OBJECT_0 && ReleaseMutex(turns[i]) && !ReleaseMutex(turns[i]) && GetLastError() == ERROR_NOT_OWNER);
        CloseHandle(counts[i]); CloseHandle(turns[i]); CloseHandle(flags[i]);
    }
    ping = CreateEventW(NULL, FALSE, FALSE, NULL); pong = CreateEventW(NULL, FALSE, FALSE, NULL);
    h[0] = start(answers, 0);
    for (int i = 0; i < rounds; i++) if (!SetEvent(ping) || WaitForSingleObject(pong, 20000)) { bad++; break; }
    ended(h, 1);
    CHECK(!bad);
    CloseHandle(ping); CloseHandle(pong);

    // A mutex that is had more often than fits in its word, and one whose owner ended with it.
    HANDLE m = CreateMutexW(NULL, TRUE, NULL);
    int n = 1;
    while (n < 600 && WaitForSingleObject(m, 0) == WAIT_OBJECT_0) n++;
    CHECK(n == 600);
    while (n && ReleaseMutex(m)) n--;
    CHECK(n == 0 && !ReleaseMutex(m) && GetLastError() == ERROR_NOT_OWNER);
    h[0] = start(keeps, (INT_PTR)m);
    ended(h, 1);
    CHECK(WaitForSingleObject(m, 1000) == WAIT_ABANDONED);
    CHECK(WaitForSingleObject(m, 0) == WAIT_OBJECT_0 && ReleaseMutex(m) && ReleaseMutex(m) && !ReleaseMutex(m));
    CloseHandle(m);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 3) return part(argv[1], argv[2]);
    const char *only = argc > 1 ? argv[1] : "";
#define PART(f) if (!*only || !strcmp(only, #f)) f()
    PART(signals); PART(mutexes); PART(ports); PART(keys); PART(handles); PART(pools); PART(timers); PART(twice); PART(across); PART(looked_at); PART(crowded);
    printf("signals: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
