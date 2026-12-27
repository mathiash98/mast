// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Files between processes and between handles: sharing modes, locks of ranges, and that both go with a process that is killed; what views
// show, operations that end later, and messages of several threads.
// What is expected is from the pages of CreateFileW, LockFile, LockFileEx, UnlockFile and _locking, and from MS-FSA.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/locking.h>

static int wrong, checks;
static void check(int ok, const char *what) { checks++; if (!ok) { wrong++; printf("  not ok: %s (last error %lu)\n", what, GetLastError()); } }
#define FAILS(call, code, what) do { SetLastError(0); int r_ = !(call); check(r_ && GetLastError() == (code), what); } while (0)

static HANDLE file(const char *name, DWORD access, DWORD share, DWORD how) { SetLastError(0); return CreateFileA(name, access, share, NULL, how, 0, NULL); }
static BOOL lock(HANDLE h, DWORD flags, DWORD at, DWORD size, HANDLE event) {
    static OVERLAPPED o;
    memset(&o, 0, sizeof o);
    o.Offset = at;
    o.hEvent = event;
    return LockFileEx(h, flags, 0, size, 0, &o);
}
static BOOL write_at(HANDLE h, DWORD at) { DWORD n; SetFilePointer(h, at, NULL, FILE_BEGIN); return WriteFile(h, "x", 1, &n, NULL); }
static BOOL read_at(HANDLE h, DWORD at) { char c; DWORD n; SetFilePointer(h, at, NULL, FILE_BEGIN); return ReadFile(h, &c, 1, &n, NULL); }
enum { NOW = LOCKFILE_FAIL_IMMEDIATELY, ALONE = LOCKFILE_EXCLUSIVE_LOCK };

static char self[MAX_PATH];
static HANDLE start(const char *what, const char *name, PROCESS_INFORMATION *p) {
    char line[2 * MAX_PATH];
    STARTUPINFOA s = {sizeof s};
    snprintf(line, sizeof line, "\"%s\" child %s %s", self, what, name);
    if (!CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &s, p)) return NULL;
    return p->hProcess;
}
static int ask(const char *what, const char *name) {
    PROCESS_INFORMATION p;
    DWORD code = 1000;
    if (!start(what, name, &p)) return -1;
    WaitForSingleObject(p.hProcess, 20000);
    GetExitCodeProcess(p.hProcess, &code);
    CloseHandle(p.hProcess);
    CloseHandle(p.hThread);
    return (int)code;
}
// Another process: its answer is the last error, or 0.
static int child(const char *what, const char *name) {
    HANDLE h;
    if (!strcmp(what, "read")) return file(name, GENERIC_READ, 7, OPEN_EXISTING) == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    if (!strcmp(what, "attributes")) return file(name, FILE_READ_ATTRIBUTES, 0, OPEN_EXISTING) == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    if (!strcmp(what, "write")) return file(name, GENERIC_WRITE, 7, OPEN_EXISTING) == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    if (!strcmp(what, "replace")) return file(name, GENERIC_WRITE, 7, CREATE_ALWAYS) == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    if (!strcmp(what, "delete")) return DeleteFileA(name) ? 0 : GetLastError();
    if (!strcmp(what, "keep")) {
        // Has the file for itself, and a lock in another, until it is killed.
        char other[MAX_PATH];
        snprintf(other, sizeof other, "%s.locks", name);
        h = file(name, GENERIC_READ, 0, OPEN_EXISTING);
        HANDLE l = file(other, GENERIC_READ | GENERIC_WRITE, 7, OPEN_ALWAYS);
        if (h == INVALID_HANDLE_VALUE || !lock(l, NOW | ALONE, 0, 10, NULL)) return 1;
        SetEvent(OpenEventA(EVENT_MODIFY_STATE, FALSE, "files ready"));
        Sleep(60000);
        return 2;
    }
    if (!strncmp(what, "inherited", 9)) {
        // The lock belongs to the parent's handle, which this one's is a copy of: it reads, but not there.
        h = (HANDLE)(ULONG_PTR)strtoull(what + 9, NULL, 10);
        return read_at(h, 200) && !read_at(h, 100) && GetLastError() == ERROR_LOCK_VIOLATION ? 0 : 1;
    }
    if (!strcmp(what, "section")) {
        // The parent's section of a file by its name: opened, and made again.
        h = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, "files section");
        char *v = h ? MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, 0) : NULL;
        if (!v || strcmp(v + 100, "parent")) return 901;
        strcpy(v + 200, "child");
        SetLastError(0);
        HANDLE again = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, "files section");
        if (!again || GetLastError() != ERROR_ALREADY_EXISTS) return 902;
        char *w = MapViewOfFile(again, FILE_MAP_READ, 0, 0, 0);
        return w && !strcmp(w + 200, "child") ? 0 : 903;
    }
    if (!strcmp(what, "code")) {
        h = OpenFileMappingA(FILE_MAP_ALL_ACCESS | FILE_MAP_EXECUTE, FALSE, "files code");
        return h && MapViewOfFile(h, FILE_MAP_WRITE | FILE_MAP_EXECUTE, 0, 0, 0) ? 0 : GetLastError();
    }
    h = file(name, GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING);
    if (h == INVALID_HANDLE_VALUE) return 900;
    if (!strcmp(what, "put")) { DWORD n; SetFilePointer(h, 70000, NULL, FILE_BEGIN); return WriteFile(h, "process", 8, &n, NULL) ? 0 : 1; }
    if (!strcmp(what, "lock")) return lock(h, NOW | ALONE, 100, 10, NULL) ? 0 : GetLastError();
    if (!strcmp(what, "lock-shared")) return lock(h, NOW, 100, 10, NULL) ? 0 : GetLastError();
    if (!strcmp(what, "lock-beside")) return lock(h, NOW | ALONE, 110, 10, NULL) && lock(h, NOW | ALONE, 90, 10, NULL) ? 0 : GetLastError();
    if (!strcmp(what, "read-locked")) return read_at(h, 105) ? 0 : GetLastError();
    if (!strcmp(what, "write-locked")) return write_at(h, 109) ? 0 : GetLastError();
    if (!strcmp(what, "wait")) {
        SetEvent(OpenEventA(EVENT_MODIFY_STATE, FALSE, "files ready"));
        DWORD from = GetTickCount();
        if (!lock(h, ALONE, 100, 10, NULL)) return GetLastError();
        return GetTickCount() - from >= 100 ? 0 : 901;
    }
    return 999;
}

static DWORD WINAPI unlocker(void *h) { Sleep(150); return UnlockFile(h, 100, 0, 10, 0); }

static void sharing(const char *name) {
    HANDLE a = file(name, GENERIC_READ | GENERIC_WRITE, 0, CREATE_ALWAYS), b;
    check(a != INVALID_HANDLE_VALUE, "a new file for this process alone");
    check(file(name, GENERIC_READ, 7, OPEN_EXISTING) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION, "share 0: another handle");
    check(ask("read", name) == ERROR_SHARING_VIOLATION, "share 0: another process reads");
    check(ask("write", name) == ERROR_SHARING_VIOLATION, "share 0: another process writes");
    check(ask("delete", name) == ERROR_SHARING_VIOLATION, "share 0: another process deletes");
    check(ask("attributes", name) == 0, "share 0: another process may ask for attributes");
    check(write_at(a, 299), "300 bytes");
    check(ask("replace", name) == ERROR_SHARING_VIOLATION && GetFileSize(a, NULL) == 300, "a replace that fails leaves what is there");
    CloseHandle(a);
    a = file(name, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING);
    check(ask("read", name) == 0, "FILE_SHARE_READ: another process reads");
    check(ask("write", name) == ERROR_SHARING_VIOLATION, "FILE_SHARE_READ: another process writes");
    // The file isn't open any more when its last handle has closed, though a section needs it.
    HANDLE m = CreateFileMappingA(a, NULL, PAGE_READONLY, 0, 0, NULL);
    DuplicateHandle(GetCurrentProcess(), a, GetCurrentProcess(), &b, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CloseHandle(a);
    check(ask("write", name) == ERROR_SHARING_VIOLATION, "a second handle keeps the sharing mode");
    CloseHandle(b);
    check(m && ask("write", name) == 0, "a section doesn't");
    CloseHandle(m);

    PROCESS_INFORMATION p;
    char other[MAX_PATH];
    snprintf(other, sizeof other, "%s.locks", name);
    HANDLE ready = CreateEventA(NULL, FALSE, FALSE, "files ready");
    start("keep", name, &p);
    check(WaitForSingleObject(ready, 20000) == WAIT_OBJECT_0, "the other process has them");
    check(file(name, GENERIC_READ, 7, OPEN_EXISTING) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION, "another process has it for itself");
    a = file(other, GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING);
    FAILS(lock(a, NOW | ALONE, 5, 1, NULL), ERROR_LOCK_VIOLATION, "another process has the lock");
    TerminateProcess(p.hProcess, 3);
    WaitForSingleObject(p.hProcess, 20000);
    b = file(name, GENERIC_READ, 7, OPEN_EXISTING);
    check(b != INVALID_HANDLE_VALUE, "it was killed: its file is free");
    check(lock(a, NOW | ALONE, 5, 1, NULL), "it was killed: its lock is gone");
    CloseHandle(a);
    CloseHandle(b);
    CloseHandle(ready);
    CloseHandle(p.hProcess);
    CloseHandle(p.hThread);
    DeleteFileA(other);
}

static void locks(const char *name) {
    HANDLE a = file(name, GENERIC_READ | GENERIC_WRITE, 7, CREATE_ALWAYS), b = file(name, GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING);
    write_at(a, 299);
    check(LockFile(a, 100, 0, 10, 0), "a lock");
    FAILS(LockFile(b, 109, 0, 5, 0), ERROR_LOCK_VIOLATION, "another handle of the process");
    FAILS(LockFile(a, 100, 0, 10, 0), ERROR_LOCK_VIOLATION, "the same handle again");
    check(lock(a, NOW, 100, 10, NULL), "a shared one of the same handle over it");
    check(ask("lock", name) == ERROR_LOCK_VIOLATION && ask("lock-shared", name) == ERROR_LOCK_VIOLATION, "another process");
    check(ask("lock-beside", name) == 0, "another process beside it");
    check(ask("read-locked", name) == ERROR_LOCK_VIOLATION && ask("write-locked", name) == ERROR_LOCK_VIOLATION, "another process reads and writes there");
    FAILS(read_at(b, 100), ERROR_LOCK_VIOLATION, "another handle reads there");
    FAILS(write_at(b, 109), ERROR_LOCK_VIOLATION, "another handle writes there");
    check(read_at(b, 99) && write_at(b, 110) && read_at(a, 100), "beside it, and the owner's reads");
    FAILS(UnlockFile(a, 100, 0, 9, 0), ERROR_NOT_LOCKED, "a part can't be unlocked");
    FAILS(UnlockFile(b, 100, 0, 10, 0), ERROR_NOT_LOCKED, "nor by another handle");
    check(UnlockFile(a, 100, 0, 10, 0), "the exclusive one goes first");
    check(ask("lock", name) == ERROR_LOCK_VIOLATION && ask("lock-shared", name) == 0 && ask("read-locked", name) == 0, "then the shared one is left");
    FAILS(write_at(a, 100), ERROR_LOCK_VIOLATION, "a shared lock keeps its owner from writing too");
    check(UnlockFile(a, 100, 0, 10, 0), "the shared one");
    FAILS(UnlockFile(a, 100, 0, 10, 0), ERROR_NOT_LOCKED, "and there is none any more");
    check(LockFile(a, 0, 0x7FFFFFFF, 0xFFFFFFFF, 0) && UnlockFile(a, 0, 0x7FFFFFFF, 0xFFFFFFFF, 0), "far beyond the file's end");

    // A closed handle's locks go.
    LockFile(b, 0, 0, 1, 0);
    CloseHandle(b);
    check(LockFile(a, 0, 0, 1, 0) && UnlockFile(a, 0, 0, 1, 0), "after the owner closed");
    b = file(name, FILE_READ_ATTRIBUTES, 7, OPEN_EXISTING);
    FAILS(LockFile(b, 0, 0, 1, 0), ERROR_ACCESS_DENIED, "a handle that neither reads nor writes");
    CloseHandle(b);

    // Waits: another process's, a thread's, and an overlapped one's.
    PROCESS_INFORMATION p;
    DWORD code = 1000, n;
    HANDLE ready = CreateEventA(NULL, FALSE, FALSE, "files ready");
    LockFile(a, 100, 0, 10, 0);
    start("wait", name, &p);
    WaitForSingleObject(ready, 20000);
    Sleep(150);
    UnlockFile(a, 100, 0, 10, 0);
    WaitForSingleObject(p.hProcess, 20000);
    GetExitCodeProcess(p.hProcess, &code);
    check(code == 0, "another process waited for it");
    CloseHandle(p.hProcess);
    CloseHandle(p.hThread);
    LockFile(a, 100, 0, 10, 0);
    b = file(name, GENERIC_READ, 7, OPEN_EXISTING);
    HANDLE t = CreateThread(NULL, 0, unlocker, a, 0, NULL);
    DWORD from = GetTickCount();
    check(lock(b, 0, 100, 10, NULL) && GetTickCount() - from >= 100, "a thread waited for it");
    WaitForSingleObject(t, 20000);
    CloseHandle(t);
    CloseHandle(b);

    b = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 7, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    OVERLAPPED o = {0};
    o.Offset = 100;
    o.hEvent = CreateEventA(NULL, TRUE, TRUE, NULL);
    LockFile(a, 100, 0, 10, 0);
    FAILS(LockFileEx(b, ALONE, 0, 10, 0, &o), ERROR_IO_PENDING, "an overlapped one goes on");
    check(WaitForSingleObject(o.hEvent, 30) == WAIT_TIMEOUT, "its event isn't set yet");
    FAILS(GetOverlappedResult(b, &o, &n, FALSE), ERROR_IO_INCOMPLETE, "nor is it done");
    UnlockFile(a, 100, 0, 10, 0);
    check(WaitForSingleObject(o.hEvent, 20000) == WAIT_OBJECT_0 && GetOverlappedResult(b, &o, &n, FALSE), "until it has the lock");
    FAILS(LockFile(a, 100, 0, 10, 0), ERROR_LOCK_VIOLATION, "which it has");
    UnlockFileEx(b, 0, 10, 0, &o);
    LockFile(a, 100, 0, 10, 0);
    LockFileEx(b, ALONE, 0, 10, 0, &o);
    check(CancelIoEx(b, &o), "it can be cancelled");
    FAILS(GetOverlappedResult(b, &o, &n, TRUE), ERROR_OPERATION_ABORTED, "and says so");
    LockFileEx(b, ALONE, 0, 10, 0, &o);
    CloseHandle(b);
    check(WaitForSingleObject(o.hEvent, 20000) == WAIT_OBJECT_0, "and ends when its handle closes");
    CloseHandle(o.hEvent);
    UnlockFile(a, 100, 0, 10, 0);

    // A handle that a child inherits doesn't take the lock along.
    char what[64];
    SetHandleInformation(a, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    LockFile(a, 100, 0, 10, 0);
    snprintf(what, sizeof what, "inherited%llu", (unsigned long long)(ULONG_PTR)a);
    check(ask(what, name) == 0, "an inherited handle has no part in the lock");
    CloseHandle(a);

    int x = open(name, O_RDWR | O_BINARY), y = open(name, O_RDWR | O_BINARY);
    lseek(x, 10, SEEK_SET);
    lseek(y, 10, SEEK_SET);
    check(!_locking(x, _LK_NBLCK, 5), "_locking");
    errno = 0;
    check(_locking(y, _LK_NBLCK, 5) == -1 && errno == EACCES, "_locking of another descriptor");
    check(!_locking(x, _LK_UNLCK, 5) && _locking(x, _LK_UNLCK, 5) == -1 && errno == EACCES, "_locking unlocks once");
    check(!_locking(y, _LK_LOCK, 5), "_locking then");
    close(x);
    close(y);
    CloseHandle(ready);
}

// A view that only reads has the file's pages: it sees what is written later, also by others.
static void views(const char *name) {
    HANDLE a = file(name, GENERIC_READ | GENERIC_WRITE, 7, CREATE_ALWAYS), r = file(name, GENERIC_READ, 7, OPEN_EXISTING);
    SetFilePointer(a, 100000, NULL, FILE_BEGIN);
    SetEndOfFile(a);
    HANDLE m = CreateFileMappingA(a, NULL, PAGE_READWRITE, 0, 0, NULL), n = CreateFileMappingA(r, NULL, PAGE_READONLY, 0, 0, NULL);
    char *w = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0), *c = MapViewOfFile(m, FILE_MAP_COPY, 0, 0, 0);
    const char *v = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0), *o = MapViewOfFile(n, FILE_MAP_READ, 0, 65536, 0);
    check(w && c && v && o, "views");
    if (!w || !c || !v || !o) return;
    check(!v[10] && !o[4464], "a new file has zeros");
    strcpy(w + 10, "view");
    strcpy(w + 70000, "other");
    check(!strcmp(v + 10, "view") && !strcmp(o + 4464, "other"), "what another view writes");
    DWORD got, old;
    SetFilePointer(a, 10, NULL, FILE_BEGIN);
    WriteFile(a, "file", 5, &got, NULL);
    check(!strcmp(v + 10, "file") && !strcmp(w + 10, "file"), "what WriteFile writes");
    check(ask("put", name) == 0 && !strcmp(v + 70000, "process") && !strcmp(o + 4464, "process"), "what another process writes");
    strcpy(c + 10, "copy");
    check(!strcmp(v + 10, "file") && !strcmp(c + 10, "copy"), "a copying view keeps its writes");
    MEMORY_BASIC_INFORMATION i;
    check(VirtualQuery(o, &i, sizeof i) && i.Protect == PAGE_READONLY && i.Type == MEM_MAPPED && i.RegionSize == 36864, "its pages");
    check(!VirtualProtect((void *)o, 10, PAGE_READWRITE, &old), "nobody can make it writable");
    check(!ReadFile(a, (void *)o, 10, &got, NULL) && GetLastError() == ERROR_NOACCESS, "nor read into it");
    check(UnmapViewOfFile(v) && UnmapViewOfFile(o) && UnmapViewOfFile(w) && UnmapViewOfFile(c), "unmapped");
    CloseHandle(m);
    CloseHandle(n);

    // A section of a file has its name in every process.
    SetLastError(1);
    m = CreateFileMappingA(a, NULL, PAGE_READWRITE, 0, 0, "files section");
    check(m && GetLastError() == 0, "a new section with a name");
    w = MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    strcpy(w + 100, "parent");
    int said = ask("section", name);
    check(said == 0, "another process finds it");
    if (said) printf("  it said %d\n", said);
    check(!strcmp(w + 200, "child"), "and writes to the file");
    UnmapViewOfFile(w);
    CloseHandle(m);
    check(!OpenFileMappingA(FILE_MAP_READ, FALSE, "files section") && GetLastError() == ERROR_FILE_NOT_FOUND, "it goes with its last handle");
    m = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_EXECUTE_READWRITE, 0, 4096, "files code");
    check(m && ask("code", name) == 0, "a section of memory for code is one in another process too");
    CloseHandle(m);
    CloseHandle(a);
    CloseHandle(r);
}

// Operations that end later, and what waits for them.
static HANDLE pipe_pair(const char *name, DWORD mode, DWORD flags, HANDLE *client) {
    HANDLE s = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX | flags, mode, 1, 4096, 4096, 0, NULL);
    *client = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, flags, NULL);
    if (mode & PIPE_READMODE_MESSAGE) { DWORD m = PIPE_READMODE_MESSAGE; SetNamedPipeHandleState(*client, &m, NULL, NULL); }
    return s;
}
static VOID CALLBACK called(ULONG_PTR to) { ++*(int *)to; }
typedef struct { union { LONG status; PVOID p; }; ULONG_PTR n; } BLOCK;
typedef LONG (WINAPI *READER)(HANDLE, HANDLE, PVOID, PVOID, BLOCK *, PVOID, ULONG, LARGE_INTEGER *, ULONG *);
static void overlapped(const char *file_name) {
    const char *name = "\\\\.\\pipe\\files overlapped";
    HANDLE c, s = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 1, 4096, 4096, 0, NULL);
    OVERLAPPED o = {0}, p = {0};
    DWORD n = 0, start;
    int ran = 0;
    // Without an event the file itself is waited for.
    check(WaitForSingleObject(s, 0) == WAIT_OBJECT_0, "a file with nothing to do is set");
    check(!ConnectNamedPipe(s, &o) && GetLastError() == ERROR_IO_PENDING, "ConnectNamedPipe waits");
    check(WaitForSingleObject(s, 0) == WAIT_TIMEOUT, "so the pipe isn't set");
    check(!GetOverlappedResult(s, &o, &n, FALSE) && GetLastError() == ERROR_IO_INCOMPLETE, "GetOverlappedResult doesn't wait");
    check(!GetOverlappedResultEx(s, &o, &n, 0, FALSE) && GetLastError() == ERROR_IO_INCOMPLETE, "nor GetOverlappedResultEx for no time");
    start = GetTickCount();
    check(!GetOverlappedResultEx(s, &o, &n, 60, FALSE) && GetLastError() == WAIT_TIMEOUT, "GetOverlappedResultEx's time");
    start = GetTickCount() - start;
    check(start >= 40 && start < 5000, "is over when it is");
    QueueUserAPC(called, GetCurrentThread(), (ULONG_PTR)&ran);
    check(!GetOverlappedResultEx(s, &o, &n, INFINITE, TRUE) && GetLastError() == WAIT_IO_COMPLETION && ran == 1, "an APC ends an alertable one");
    c = CreateFileA("//./pipe/Files Overlapped", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    check(c != INVALID_HANDLE_VALUE, "a pipe's name with slashes");
    check(GetOverlappedResultEx(s, &o, &n, 10000, FALSE), "the client came");
    check(WaitForSingleObject(s, 10000) == WAIT_OBJECT_0, "and the pipe is set");

    // A packet for each operation that didn't fail, and an event always.
    HANDLE port = CreateIoCompletionPort(s, NULL, 5, 0), e = CreateEventA(NULL, TRUE, FALSE, NULL);
    ULONG_PTR key;
    OVERLAPPED *got;
    char text[64];
    WriteFile(c, "a message", 9, &n, NULL);
    check(!ReadFile(s, text, 4, NULL, &p) && GetLastError() == ERROR_MORE_DATA, "a part of a message");
    check(!GetQueuedCompletionStatus(port, &n, &key, &got, 1000) && GetLastError() == ERROR_MORE_DATA && got == &p && n == 4, "has its packet");
    check(ReadFile(s, text, sizeof text, NULL, &p), "the rest");
    check(GetQueuedCompletionStatus(port, &n, &key, &got, 1000) && got == &p && n == 5, "too");
    check(SetFileCompletionNotificationModes(s, FILE_SKIP_COMPLETION_PORT_ON_SUCCESS | FILE_SKIP_SET_EVENT_ON_HANDLE), "its modes");
    p.hEvent = e;
    WriteFile(c, "a message", 9, &n, NULL);
    check(ReadFile(s, text, sizeof text, NULL, &p) && WaitForSingleObject(e, 0) == WAIT_OBJECT_0, "an event of its own is always set");
    check(!GetQueuedCompletionStatus(port, &n, &key, &got, 0) && !got, "and no packet comes");
    check(!ReadFile(s, text, sizeof text, NULL, &p) && GetLastError() == ERROR_IO_PENDING && WaitForSingleObject(e, 0) == WAIT_TIMEOUT, "a read waits");
    check(CancelIoEx(s, &p) && !GetOverlappedResult(s, &p, &n, TRUE) && GetLastError() == ERROR_OPERATION_ABORTED, "until it is cancelled");
    check(!GetQueuedCompletionStatus(port, &n, &key, &got, 1000) && GetLastError() == ERROR_OPERATION_ABORTED && got == &p, "which has a packet");

    // NtReadFile waits no more than ReadFile.
    READER read = (READER)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtReadFile");
    BLOCK b = {{0}, 0};
    ResetEvent(e);
    check(read(s, e, NULL, NULL, &b, text, sizeof text, NULL, NULL) == 0x103, "NtReadFile is pending");
    WriteFile(c, "native", 6, &n, NULL);
    check(WaitForSingleObject(e, 10000) == WAIT_OBJECT_0 && b.status == 0 && b.n == 6 && !memcmp(text, "native", 6), "and ends with the message");
    CloseHandle(c);
    CloseHandle(s);
    CloseHandle(port);

    // A client that came first.
    s = pipe_pair("\\\\.\\pipe\\files first", PIPE_TYPE_BYTE, FILE_FLAG_OVERLAPPED, &c);
    port = CreateIoCompletionPort(s, NULL, 6, 0);
    check(!ConnectNamedPipe(s, &o) && GetLastError() == ERROR_PIPE_CONNECTED, "a client that came before");
    check(!GetQueuedCompletionStatus(port, &n, &key, &got, 50) && !got, "has no packet");
    // More than there is room for.
    static char big[1 << 20], back[1 << 20];
    for (int i = 0; i < (int)sizeof big; i++) big[i] = (char)(i * 7 + (i >> 9));
    ResetEvent(e);
    p.hEvent = e;
    check(!WriteFile(c, big, sizeof big, NULL, &p) && GetLastError() == ERROR_IO_PENDING, "a long write goes on");
    OVERLAPPED q = {0}, r = {0};
    q.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    check(!WriteFile(c, "end", 3, NULL, &q) && GetLastError() == ERROR_IO_PENDING, "the next waits for its turn");
    check(WaitForSingleObject(e, 30) == WAIT_TIMEOUT, "while nobody reads");
    r.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    DWORD all = 0;
    while (all < sizeof big) {
        if (!ReadFile(s, back + all, sizeof big - all, NULL, &r) && GetLastError() != ERROR_IO_PENDING) break;
        if (!GetOverlappedResult(s, &r, &n, TRUE)) break;
        all += n;
    }
    check(all == sizeof big && !memcmp(big, back, sizeof big), "all of it comes");
    check(GetOverlappedResult(c, &p, &n, TRUE) && n == sizeof big, "and the write has ended");
    if (!ReadFile(s, text, sizeof text, NULL, &r)) GetOverlappedResult(s, &r, &n, TRUE);
    check(!memcmp(text, "end", 3) && GetOverlappedResult(c, &q, &n, TRUE) && n == 3, "then the next");
    check(!WriteFile(c, big, sizeof big, NULL, &p) && GetLastError() == ERROR_IO_PENDING && CancelIoEx(c, &p) &&
          !GetOverlappedResult(c, &p, &n, TRUE) && GetLastError() == ERROR_OPERATION_ABORTED, "a write is cancelled");
    CloseHandle(c);
    CloseHandle(s);
    CloseHandle(port);

    // DeviceIoControl tells the event: FSCTL_SET_SPARSE.
    HANDLE f = CreateFileA(file_name, GENERIC_READ | GENERIC_WRITE, 7, NULL, OPEN_ALWAYS, FILE_FLAG_OVERLAPPED, NULL);
    ResetEvent(e);
    check((DeviceIoControl(f, 0x900C4, NULL, 0, NULL, 0, NULL, &p) || GetLastError() == ERROR_IO_PENDING) && WaitForSingleObject(e, 1000) == WAIT_OBJECT_0, "DeviceIoControl's event");
    CloseHandle(f);
}

// Messages of several threads on one pipe stay whole.
static HANDLE near_end, far_end;
static LONG spoiled, arrived;
static DWORD WINAPI writes(void *number) {
    DWORD *m = malloc(40000), n;
    for (DWORD i = 0; i < 400; i++) {
        DWORD words = 1 + (i * 37 + (DWORD)(ULONG_PTR)number * 11) % (i % 20 ? 50 : 9000);
        for (DWORD k = 0; k < words; k++) m[k] = words;
        if (!WriteFile(near_end, m, 4 * words, &n, NULL) || n != 4 * words) InterlockedIncrement(&spoiled);
    }
    free(m);
    return 0;
}
static DWORD WINAPI reads(void *unused) {
    DWORD *m = malloc(40000), n;
    while (ReadFile(far_end, m, 40000, &n, NULL) && n) {
        for (DWORD k = 0; k < n / 4; k++) if (4 * m[k] != n) { InterlockedIncrement(&spoiled); break; }
        InterlockedIncrement(&arrived);
    }
    free(m);
    return 0;
}
static void messages(void) {
    near_end = pipe_pair("\\\\.\\pipe\\files messages", PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 0, &far_end);
    HANDLE w[3], r[2];
    for (int i = 0; i < 3; i++) w[i] = CreateThread(NULL, 0, writes, (void *)(ULONG_PTR)i, 0, NULL);
    for (int i = 0; i < 2; i++) r[i] = CreateThread(NULL, 0, reads, NULL, 0, NULL);
    check(WaitForMultipleObjects(3, w, TRUE, 30000) == WAIT_OBJECT_0, "threads write messages");
    DWORD n;
    WriteFile(near_end, "", 0, &n, NULL);
    WriteFile(near_end, "", 0, &n, NULL);
    check(WaitForMultipleObjects(2, r, TRUE, 30000) == WAIT_OBJECT_0, "threads read them");
    check(arrived == 1200 && !spoiled, "each message is whole");
    if (arrived != 1200 || spoiled) printf("  %ld came, %ld of them spoiled\n", (long)arrived, (long)spoiled);
}

int main(int argc, char **argv) {
    if (argc > 3 && !strcmp(argv[1], "child")) return child(argv[2], argv[3]);
    char folder[MAX_PATH], name[MAX_PATH];
    GetModuleFileNameA(NULL, self, sizeof self);
    GetTempPathA(sizeof folder, folder);
    snprintf(name, sizeof name, "%sfiles%lu.dat", folder, GetCurrentProcessId());
    setvbuf(stdout, NULL, _IONBF, 0);
    sharing(name);
    locks(name);
    views(name);
    overlapped(name);
    messages();
    check(DeleteFileA(name), "nothing has it any more");
    printf("files of %d-bit processes: %d checks, %d wrong\n", (int)(8 * sizeof(void *)), checks, wrong);
    return wrong != 0;
}
