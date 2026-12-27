// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Files between processes and between handles: sharing modes, locks of ranges, and that both go with a process that is killed; what views
// show, operations that end later, and messages of several threads. With `links`, what the Mac's symbolic links are to a program.
// What is expected is from the pages of CreateFileW, LockFile, LockFileEx, UnlockFile and _locking, and from MS-FSA.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <winioctl.h>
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
    if (!strcmp(what, "move")) {
        char to[MAX_PATH + 80];
        snprintf(to, sizeof to, "%s.moved", name);
        return MoveFileA(name, to) ? 0 : GetLastError();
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
// Several threads that write to a pipe at once, whose server never called ConnectNamedPipe: the first of them meets the client, and the
// others don't wait for one more, or hear that nobody listens.
static DWORD WINAPI says(void *go) {
    DWORD n;
    WaitForSingleObject(go, INFINITE);
    return WriteFile(near_end, "abcd", 4, &n, NULL) && n == 4;
}
static void first_writers(void) {
    int late = 0, lost = 0;
    for (int k = 0; k < 60; k++) {
        near_end = pipe_pair("\\\\.\\pipe\\files first", PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 0, &far_end);
        HANDLE go = CreateEventA(NULL, TRUE, FALSE, NULL), w[4];
        for (int i = 0; i < 4; i++) w[i] = CreateThread(NULL, 0, says, go, 0, NULL);
        Sleep(1);
        SetEvent(go);
        if (WaitForMultipleObjects(4, w, TRUE, 5000) != WAIT_OBJECT_0) { late++; break; }
        for (int i = 0; i < 4; i++) { DWORD ok = 0, n; char b[8]; GetExitCodeThread(w[i], &ok); if (ok) ReadFile(far_end, b, sizeof b, &n, NULL); else lost++; CloseHandle(w[i]); }
        CloseHandle(go); CloseHandle(near_end); CloseHandle(far_end);
    }
    check(!late && !lost, "the first writers of a pipe");
    if (late || lost) printf("  %d never ended, %d failed\n", late, lost);
}
// A client that goes, and the next one: the server lets the first go and waits again, with a thread and with an event.
static DWORD WINAPI visits(void *name) {
    for (int k = 0; k < 40; k++) {
        HANDLE h;
        DWORD n;
        while ((h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL)) == INVALID_HANDLE_VALUE) Sleep(1);
        char c = (char)k, back = 0;
        if (!WriteFile(h, &c, 1, &n, NULL) || !ReadFile(h, &back, 1, &n, NULL) || back != c) InterlockedIncrement(&spoiled);
        CloseHandle(h);
    }
    return 0;
}
static void visitors(DWORD flags) {
    char name[] = "\\\\.\\pipe\\files visitors";
    HANDLE s = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX | flags, 0, 1, 4096, 4096, 0, NULL), e = CreateEventA(NULL, TRUE, FALSE, NULL);
    spoiled = 0;
    HANDLE t = CreateThread(NULL, 0, visits, name, 0, NULL);
    int wrong = 0;
    for (int k = 0; k < 40; k++) {
        OVERLAPPED o = { .hEvent = e }, r = { .hEvent = e };
        DWORD n = 0;
        char c = 99;
        if (!ConnectNamedPipe(s, flags ? &o : NULL) && GetLastError() != ERROR_PIPE_CONNECTED && (GetLastError() != ERROR_IO_PENDING || !GetOverlappedResult(s, &o, &n, TRUE))) wrong++;
        if (!ReadFile(s, &c, 1, flags ? NULL : &n, flags ? &r : NULL) && (GetLastError() != ERROR_IO_PENDING || !GetOverlappedResult(s, &r, &n, TRUE))) wrong++;
        if (c != k) wrong++;
        if (!WriteFile(s, &c, 1, flags ? NULL : &n, flags ? &r : NULL) && (GetLastError() != ERROR_IO_PENDING || !GetOverlappedResult(s, &r, &n, TRUE))) wrong++;
        FlushFileBuffers(s);
        DisconnectNamedPipe(s);
    }
    check(WaitForSingleObject(t, 10000) == WAIT_OBJECT_0 && !wrong && !spoiled, flags ? "one client after the other, with an event" : "one client after the other");
    if (wrong || spoiled) printf("  %d wrong here, %ld there\n", wrong, (long)spoiled);
    spoiled = 0;
    CloseHandle(t); CloseHandle(e); CloseHandle(s);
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
    CloseHandle(near_end); CloseHandle(far_end);
    // One that is closed with a part of a message still to be read.
    near_end = pipe_pair("\\\\.\\pipe\\files left over", PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 0, &far_end);
    char part[8];
    DWORD mode = PIPE_READMODE_MESSAGE;
    check(SetNamedPipeHandleState(far_end, &mode, NULL, NULL) && WriteFile(near_end, "more than eight", 15, &n, NULL), "a message for a pipe that is closed soon");
    check(!ReadFile(far_end, part, 8, &n, NULL) && GetLastError() == ERROR_MORE_DATA && n == 8, "a part of it");
    check(!LockFile(far_end, 0, 0, 1, 0), "a pipe has no ranges to lock");
    check(CloseHandle(far_end) && CloseHandle(near_end), "a pipe is closed with a part of a message in it");
}

// What handles of files and folders tell, and what is done by them.
static int list_with(HANDLE h, FILE_INFO_BY_HANDLE_CLASS first, FILE_INFO_BY_HANDLE_CLASS then, DWORD name_at, int *twice) {
    static char seen[64];
    DWORD64 buffer[80];
    int n = 0;
    memset(seen, 0, sizeof seen);
    *twice = 0;
    BOOL ok = GetFileInformationByHandleEx(h, first, buffer, sizeof buffer);
    for (; ok; ok = GetFileInformationByHandleEx(h, then, buffer, sizeof buffer)) {
        char *e = (char *)buffer;
        for (;;) {
            FILE_FULL_DIR_INFO *f = (FILE_FULL_DIR_INFO *)e;
            WCHAR name[40] = {0};
            int number;
            memcpy(name, e + name_at, f->FileNameLength < 78 ? f->FileNameLength : 78);
            if (swscanf(name, L"File%d.txt", &number) == 1 && number < 64) { if (seen[number]++) ++*twice; else if (f->EndOfFile.QuadPart == number) n++; }
            if (!f->NextEntryOffset) break;
            e += f->NextEntryOffset;
        }
    }
    return GetLastError() == ERROR_NO_MORE_FILES ? n : -1;
}
static void told(const char *temp) {
    char folder[MAX_PATH + 40], a[MAX_PATH + 80], b[MAX_PATH + 80], text[600], other[600];
    DWORD n;
    snprintf(folder, sizeof folder, "%sFiles-%lu", temp, GetCurrentProcessId());
    check(CreateDirectoryA(folder, NULL), "a folder");
    for (int i = 0; i < 50; i++) {
        snprintf(a, sizeof a, "%s\\File%d.txt", folder, i);
        HANDLE h = file(a, GENERIC_WRITE, 0, CREATE_NEW);
        WriteFile(h, "01234567890123456789012345678901234567890123456789", i, &n, NULL);
        CloseHandle(h);
    }
    HANDLE d = CreateFileA(folder, GENERIC_READ, 7, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    int twice;
    check(list_with(d, FileIdBothDirectoryInfo, FileIdBothDirectoryInfo, 104, &twice) == 50 && !twice, "FileIdBothDirectoryInfo has each file once");
    check(list_with(d, FileIdBothDirectoryRestartInfo, FileIdBothDirectoryInfo, 104, &twice) == 50 && !twice, "and again from the start");
    check(list_with(d, FileFullDirectoryRestartInfo, FileFullDirectoryInfo, 68, &twice) == 50 && !twice, "FileFullDirectoryInfo");
    check(list_with(d, FileIdExtdDirectoryRestartInfo, FileIdExtdDirectoryInfo, 88, &twice) == 50 && !twice, "FileIdExtdDirectoryInfo");
    char info[128];
    check(!GetFileInformationByHandleEx(d, FileStreamInfo, info, sizeof info) && GetLastError() == ERROR_HANDLE_EOF, "a folder has no stream");

    snprintf(a, sizeof a, "%s\\FILE7.TXT", folder);
    HANDLE h = file(a, GENERIC_READ | GENERIC_WRITE | DELETE, 7, OPEN_EXISTING);
    FILE_STREAM_INFO *s = (FILE_STREAM_INFO *)info;
    check(GetFileInformationByHandleEx(h, FileStreamInfo, info, sizeof info) && s->StreamNameLength == 14 && s->StreamSize.QuadPart == 7 && !memcmp(s->StreamName, L"::$DATA", 14), "a file has one");
    check(GetFileInformationByHandleEx(h, FileCompressionInfo, info, 16) && *(LONGLONG *)info == 7 && info[8] == 0, "FileCompressionInfo");
    check(GetFileInformationByHandleEx(h, FileStorageInfo, info, 28) && *(DWORD *)info == 512, "FileStorageInfo");
    check(GetFileInformationByHandleEx(h, FileAlignmentInfo, info, 4), "FileAlignmentInfo");
    DWORD hint = 1;
    check(SetFileInformationByHandle(h, FileIoPriorityHintInfo, &hint, 4), "FileIoPriorityHintInfo");

    // The volume's number is the same wherever it is told.
    DWORD wide = 0, narrow = 1, flags = 0;
    WCHAR volume[80];
    BY_HANDLE_FILE_INFORMATION facts;
    FILE_ID_INFO id;
    GetVolumeInformationA("C:\\", NULL, 0, &narrow, NULL, &flags, NULL, 0);
    check(GetVolumeInformationW(L"C:\\", NULL, 0, &wide, NULL, NULL, NULL, 0) && wide == narrow && wide, "GetVolumeInformation's number");
    check(GetFileInformationByHandle(h, &facts) && facts.dwVolumeSerialNumber == wide, "that of a file");
    check(GetFileInformationByHandleEx(h, FileIdInfo, &id, sizeof id) && (DWORD)id.VolumeSerialNumber == wide, "that of FileIdInfo");
    check(flags & FILE_PERSISTENT_ACLS && flags & FILE_SUPPORTS_SPARSE_FILES, "what the volume can do");
    check(GetVolumeNameForVolumeMountPointW(L"C:\\", volume, 80) && GetVolumeInformationW(volume, NULL, 0, &narrow, NULL, NULL, NULL, 0) && narrow == wide, "the volume by its name");

    // Names as the folder has them, or as they were given.
    n = GetFinalPathNameByHandleA(h, text, sizeof text, 0);
    check(n && strlen(text) == n && !strcmp(text + n - 10, "\\File7.txt"), "GetFinalPathNameByHandle has the folder's spelling");
    n = GetFinalPathNameByHandleA(h, text, sizeof text, FILE_NAME_OPENED);
    check(n && !strcmp(text + n - 10, "\\FILE7.TXT"), "or the program's");
    QueryDosDeviceA("C:", other, sizeof other);
    n = GetFinalPathNameByHandleA(h, text, sizeof text, VOLUME_NAME_NT);
    check(n && !strncmp(text, other, strlen(other)) && text[strlen(other)] == '\\', "the device's name");
    n = GetFinalPathNameByHandleA(h, text, sizeof text, VOLUME_NAME_GUID);
    WideCharToMultiByte(CP_ACP, 0, volume, -1, other, sizeof other, NULL, NULL);
    check(n && !strncmp(text, other, strlen(other)) && !strcmp(text + n - 10, "\\File7.txt"), "the volume's name");
    check(!GetFinalPathNameByHandleA(h, text, sizeof text, 0x10) && GetLastError() == ERROR_INVALID_PARAMETER, "a flag that there isn't");
    n = GetLongPathNameA(a, text, sizeof text);
    check(n && !strcmp(text + n - 10, "\\File7.txt"), "GetLongPathName");

    // Another opening of the same file.
    char c;
    SetFilePointer(h, 5, NULL, FILE_BEGIN);
    HANDLE r = ReOpenFile(h, GENERIC_READ, 7, 0);
    check(r != INVALID_HANDLE_VALUE && SetFilePointer(r, 0, NULL, FILE_CURRENT) == 0 && ReadFile(r, &c, 1, &n, NULL) && c == '0' && SetFilePointer(h, 0, NULL, FILE_CURRENT) == 5, "ReOpenFile has its own place");
    check(!WriteFile(r, "x", 1, &n, NULL) && GetLastError() == ERROR_ACCESS_DENIED, "and its own access");
    check(ReOpenFile(r, GENERIC_READ, 0, 0) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION, "and has to fit the others");

    // Times: three, and what is zero or left out stays.
    FILETIME made = {0x10000000, 0x01C00000}, read = {0x20000000, 0x01D00000}, written = {0x30000000, 0x01B00000}, x, y, z, zero = {0, 0};
    check(SetFileTime(h, &made, &read, &written) && GetFileTime(h, &x, &y, &z) && !CompareFileTime(&x, &made) && !CompareFileTime(&y, &read) && !CompareFileTime(&z, &written), "three times");
    check(SetFileTime(h, &zero, NULL, &read) && GetFileTime(h, &x, &y, &z) && !CompareFileTime(&x, &made) && !CompareFileTime(&z, &read), "a time of zero stays");

    // Moved by a whole path: every handle has the new name.
    WCHAR w[MAX_PATH + 80];
    char buffer[1200];
    FILE_RENAME_INFO *move = (FILE_RENAME_INFO *)buffer;
    snprintf(b, sizeof b, "%s\\Moved.txt", folder);
    n = MultiByteToWideChar(CP_ACP, 0, b, -1, w, MAX_PATH + 80);
    memset(buffer, 0, sizeof buffer);
    move->FileNameLength = 2 * (n - 1);
    memcpy(move->FileName, w, 2 * n);
    check(SetFileInformationByHandle(h, FileRenameInfo, move, sizeof *move + 2 * n), "FileRenameInfo with a whole path");
    n = GetFinalPathNameByHandleA(r, text, sizeof text, 0);
    check(n && !strcmp(text + n - 10, "\\Moved.txt"), "the other handle knows");
    CloseHandle(r);
    CloseHandle(h);

    // A file that goes when it closes is that one, not another with its old name.
    h = CreateFileA(b, GENERIC_WRITE | DELETE, 7, NULL, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    snprintf(a, sizeof a, "%s\\Later.txt", folder);
    check(h != INVALID_HANDLE_VALUE && ask("move", b) == 0, "another process moves it");
    CloseHandle(file(b, GENERIC_WRITE, 7, CREATE_NEW));
    CloseHandle(h);
    check(GetFileAttributesA(b) != INVALID_FILE_ATTRIBUTES, "a new file by the name stays");
    strcat(b, ".moved");
    check(GetFileAttributesA(b) == INVALID_FILE_ATTRIBUTES, "and the one that was opened goes");

    // Holes.
    static char block[1 << 20];
    memset(block, 'x', sizeof block);
    h = file(a, GENERIC_READ | GENERIC_WRITE, 0, CREATE_NEW);
    WriteFile(h, block, sizeof block, &n, NULL);
    LONGLONG zeros[2] = {100001, 900001}, whole[2] = {0, 1 << 20}, ranges[8];
    check(DeviceIoControl(h, FSCTL_QUERY_ALLOCATED_RANGES, whole, 16, ranges, sizeof ranges, &n, NULL) && n == 16 && ranges[0] == 0 && ranges[1] == 1 << 20, "a file is one range");
    check(DeviceIoControl(h, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &n, NULL) && GetFileInformationByHandle(h, &facts) && facts.dwFileAttributes & FILE_ATTRIBUTE_SPARSE_FILE, "a sparse file says so");
    check(DeviceIoControl(h, FSCTL_SET_ZERO_DATA, zeros, 16, NULL, 0, &n, NULL), "FSCTL_SET_ZERO_DATA");
    memset(block, 'y', sizeof block);
    SetFilePointer(h, 0, NULL, FILE_BEGIN);
    ReadFile(h, block, sizeof block, &n, NULL);
    int bad = n != sizeof block;
    for (int i = 0; i < (int)sizeof block; i++) bad |= block[i] != (i >= 100001 && i < 900001 ? 0 : 'x');
    check(!bad, "makes zeros there and nowhere else");
    check(DeviceIoControl(h, FSCTL_QUERY_ALLOCATED_RANGES, whole, 16, ranges, sizeof ranges, &n, NULL) && n == 32 && ranges[0] == 0 && ranges[1] >= 100001 && ranges[1] < 200000 &&
          ranges[2] <= 900001 && ranges[2] > 800000 && ranges[2] + ranges[3] == 1 << 20, "two ranges are left");
    check(!DeviceIoControl(h, FSCTL_QUERY_ALLOCATED_RANGES, whole, 16, ranges, 16, &n, NULL) && GetLastError() == ERROR_MORE_DATA && n == 16, "in room for one");
    USHORT format = 9;
    check(DeviceIoControl(h, FSCTL_GET_COMPRESSION, NULL, 0, &format, 2, &n, NULL) && format == 0 && DeviceIoControl(h, FSCTL_SET_COMPRESSION, &format, 2, NULL, 0, &n, NULL), "nothing is compressed");
    CloseHandle(h);

    // The stream without a name is the file.
    snprintf(text, sizeof text, "%s::$DATA", a);
    h = file(text, GENERIC_READ, 7, OPEN_EXISTING);
    check(h != INVALID_HANDLE_VALUE && GetFileSize(h, NULL) == 1 << 20, "::$DATA");
    CloseHandle(h);

    // Attributes that the Mac has nothing for.
    check(SetFileAttributesA(a, FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_READONLY) && (GetFileAttributesA(a) & 0x2107) == 7, "a system file");
    check(SetFileAttributesA(a, FILE_ATTRIBUTE_NOT_CONTENT_INDEXED) && (GetFileAttributesA(a) & 0x2107) == 0x2000 && GetFileAttributesA(a) & FILE_ATTRIBUTE_SPARSE_FILE, "one that isn't searched");
    WIN32_FIND_DATAA found;
    CloseHandle(d);
    d = FindFirstFileA(a, &found);
    check(d != INVALID_HANDLE_VALUE && (found.dwFileAttributes & 0x2107) == 0x2000, "FindFirstFile says so");
    FindClose(d);
    check(SetFileAttributesA(folder, FILE_ATTRIBUTE_READONLY) && GetFileAttributesA(folder) == (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY), "a folder that is read-only");
    check(SetFileAttributesA(folder, FILE_ATTRIBUTE_NORMAL) && GetFileAttributesA(folder) == FILE_ATTRIBUTE_DIRECTORY && SetFileAttributesA(a, FILE_ATTRIBUTE_NORMAL) && !(GetFileAttributesA(a) & 0x2107), "and nothing of that");

    // Another file in the place of one is as old as that was, and has its attributes.
    char c1[MAX_PATH + 80], c2[MAX_PATH + 80], c3[MAX_PATH + 80];
    snprintf(c1, sizeof c1, "%s\\There.txt", folder);
    snprintf(c2, sizeof c2, "%s\\New.txt", folder);
    snprintf(c3, sizeof c3, "%s\\Backup.txt", folder);
    h = file(c2, GENERIC_WRITE, 0, CREATE_NEW);
    WriteFile(h, "new", 3, &n, NULL);
    CloseHandle(h);
    check(!ReplaceFileA(c1, c2, NULL, 0, NULL, NULL) && GetLastError() == ERROR_FILE_NOT_FOUND && GetFileAttributesA(c2) != INVALID_FILE_ATTRIBUTES, "nothing to replace");
    h = file(c1, GENERIC_WRITE, 0, CREATE_NEW);
    WriteFile(h, "older", 5, &n, NULL);
    SetFileTime(h, &made, NULL, NULL);
    CloseHandle(h);
    SetFileAttributesA(c1, FILE_ATTRIBUTE_HIDDEN);
    check(ReplaceFileA(c1, c2, c3, 0, NULL, NULL) && GetFileAttributesA(c2) == INVALID_FILE_ATTRIBUTES, "ReplaceFile");
    h = file(c1, GENERIC_READ, 7, OPEN_EXISTING);
    check(GetFileSize(h, NULL) == 3 && GetFileTime(h, &x, NULL, NULL) && !CompareFileTime(&x, &made) && GetFileAttributesA(c1) & FILE_ATTRIBUTE_HIDDEN, "keeps the time and the attributes");
    CloseHandle(h);
    h = file(c3, GENERIC_READ, 7, OPEN_EXISTING);
    check(GetFileSize(h, NULL) == 5, "and the backup has the old one");
    CloseHandle(h);
    SetFileAttributesA(c1, FILE_ATTRIBUTE_NORMAL);
    SetFileAttributesA(c3, FILE_ATTRIBUTE_NORMAL);

    // The version of a file by its handle is the one by its name.
    HMODULE v = LoadLibraryA("version.dll");
    BOOL (WINAPI *by_handle)(DWORD, HANDLE, void **, DWORD *) = (void *)GetProcAddress(v, "GetFileVersionInfoByHandle");
    DWORD (WINAPI *size_of)(const char *, DWORD *) = (void *)GetProcAddress(v, "GetFileVersionInfoSizeA");
    BOOL (WINAPI *by_name)(const char *, DWORD, DWORD, void *) = (void *)GetProcAddress(v, "GetFileVersionInfoA");
    GetSystemDirectoryA(text, sizeof text);
    strcat(text, "\\kernel32.dll");
    void *p1 = NULL, *p2;
    DWORD n1 = 0, n2 = size_of(text, NULL);
    p2 = malloc(n2 + 1);
    h = file(text, GENERIC_READ, 7, OPEN_EXISTING);
    check(by_handle && n2 && by_name(text, 0, n2, p2) && by_handle(0, h, &p1, &n1) && n1 == n2 && !memcmp(p1, p2, n1), "GetFileVersionInfoByHandle");
    LocalFree(p1);
    free(p2);
    CloseHandle(h);
    h = file(a, GENERIC_READ, 7, OPEN_EXISTING);
    check(!by_handle(0, h, &p1, &n1) && GetLastError() == ERROR_RESOURCE_DATA_NOT_FOUND && !p1, "a file without a version");
    CloseHandle(h);

    snprintf(b, sizeof b, "%s\\*", folder);
    d = FindFirstFileA(b, &found);
    do { snprintf(b, sizeof b, "%s\\%s", folder, found.cFileName); DeleteFileA(b); } while (FindNextFileA(d, &found));
    FindClose(d);
    check(RemoveDirectoryA(folder), "all of it goes");
}

// The Mac's symbolic links, of which run.sh makes some in new folders A to L: `dir` leads to ..\safe, `file` to ..\safe\one.txt, `lost`
// to nothing, `out` and `outfile` out of the drive, and `sub\again` to ..\..\safe. What is behind one must be there after all that
// takes the folders away. What is expected is from the pages "Symbolic Link Effects on File Systems Functions", RemoveDirectory,
// WIN32_FIND_DATA and FILE_ATTRIBUTE_TAG_INFO, and from MS-FSCC 2.1.2.4 and 2.4.
enum { ITSELF = FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, FOLDER_LINK = 0x410, FILE_LINK = 0x420 };
static HANDLE by(const char *name, DWORD access, DWORD flags) { return CreateFileA(name, access, 7, NULL, OPEN_EXISTING, flags, NULL); }
static int has(const char *name, const char *text) {
    char c[64] = "";
    DWORD n = 0;
    HANDLE h = by(name, GENERIC_READ, 0);
    if (h == INVALID_HANDLE_VALUE) return 0;
    ReadFile(h, c, 63, &n, NULL);
    CloseHandle(h);
    return n == strlen(text) && !memcmp(c, text, n);
}
static void safe(const char *after) {
    char what[200];
    snprintf(what, sizeof what, "what links lead to is there after %s", after);
    check(has("safe\\one.txt", "canary") && has("safe\\deep\\two.txt", "canary") && GetFileAttributesA("safe\\one.txt") == 0x20 && GetFileAttributesA("safe") == 0x10, what);
}
static DWORD found(const char *name, WIN32_FIND_DATAA *d) {
    memset(d, 0, sizeof *d);
    HANDLE f = FindFirstFileA(name, d);
    if (f == INVALID_HANDLE_VALUE) return INVALID_FILE_ATTRIBUTES;
    FindClose(f);
    return d->dwFileAttributes;
}
// How many entries a listing by a handle has, and whether each is told as a link exactly if `links` names it.
static int listed(const char *folder, DWORD flags, int class, int restart, int name_at, int tag_at, const char *links, int *right) {
    static ULONGLONG room[1024];
    int n = 0, first = 1;
    HANDLE h = by(folder, GENERIC_READ, FILE_FLAG_BACKUP_SEMANTICS | flags);
    *right = h != INVALID_HANDLE_VALUE;
    while (GetFileInformationByHandleEx(h, first ? restart : class, room, sizeof room)) {
        first = 0;
        for (char *e = (char *)room;; e += *(DWORD *)e) {
            char name[64] = " ";
            int k = *(DWORD *)(e + 60) / 2;
            for (int i = 0; i < k && i < 60; i++) { name[i + 1] = (char)((WCHAR *)(e + name_at))[i]; name[i + 2] = ' '; name[i + 3] = 0; }
            int link = strstr(links, name) != NULL;
            if (((*(DWORD *)(e + 56) & 0x400) != 0) != link || (link && *(DWORD *)(e + tag_at) != IO_REPARSE_TAG_SYMLINK)) *right = 0;
            n++;
            if (!*(DWORD *)e) break;
        }
    }
    CloseHandle(h);
    return n;
}
// As remove_all of a C++ library and rmtree of Python do it: a link is taken away, and nothing goes on into it.
static int all_gone(const char *folder) {
    char name[MAX_PATH];
    WIN32_FIND_DATAA d;
    snprintf(name, sizeof name, "%s\\*", folder);
    HANDLE f = FindFirstFileA(name, &d);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(d.cFileName, ".") || !strcmp(d.cFileName, "..")) continue;
            snprintf(name, sizeof name, "%s\\%s", folder, d.cFileName);
            int is_folder = d.dwFileAttributes & 0x10, link = d.dwFileAttributes & 0x400 && d.dwReserved0 == IO_REPARSE_TAG_SYMLINK;
            if (is_folder && !link) all_gone(name); else if (is_folder) RemoveDirectoryA(name); else DeleteFileA(name);
        } while (FindNextFileA(f, &d));
        FindClose(f);
    }
    return RemoveDirectoryA(folder);
}
static int shell(UINT what, const char *from, const char *to) {
    int WINAPI (*operation)(LPSHFILEOPSTRUCTA) = (void *)GetProcAddress(LoadLibraryA("shell32.dll"), "SHFileOperationA");
    char a[MAX_PATH] = "", b[MAX_PATH] = "";
    GetFullPathNameA(from, sizeof a - 1, a, NULL);
    if (to) GetFullPathNameA(to, sizeof b - 1, b, NULL);
    SHFILEOPSTRUCTA o = {.wFunc = what, .pFrom = a, .pTo = b, .fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOF_NOCONFIRMMKDIR};
    return operation(&o);
}
static int reparse(const char *name, DWORD room, BYTE *to, DWORD *n) {
    HANDLE h = by(name, 0, ITSELF);
    SetLastError(0);
    int r = DeviceIoControl(h, FSCTL_GET_REPARSE_POINT, NULL, 0, to, room, n, NULL);
    DWORD e = GetLastError();
    CloseHandle(h);
    SetLastError(e);
    return r;
}
static const char *ends(const char *text, const char *end) { size_t a = strlen(text), b = strlen(end); return a >= b && !_stricmp(text + a - b, end) ? text : NULL; }

static void links(void) {
    WIN32_FIND_DATAA d;
    WIN32_FILE_ATTRIBUTE_DATA x;
    BY_HANDLE_FILE_INFORMATION i;
    FILE_ATTRIBUTE_TAG_INFO t;
    char path[MAX_PATH], line[2 * MAX_PATH];
    BYTE b[512];
    DWORD n;
    int right;
    HANDLE h;
    safe("nothing");
    // What a name is told to be: the link.
    check(GetFileAttributesA("A\\dir") == FOLDER_LINK && GetFileAttributesA("A\\dir\\") == FOLDER_LINK, "a link to a folder has its attributes");
    check(GetFileAttributesA("A\\file") == FILE_LINK && GetFileAttributesA("A\\lost") == FILE_LINK, "and one to a file, or to nothing");
    check(GetFileAttributesA("A\\out") == FOLDER_LINK && GetFileAttributesA("A\\outfile") == FILE_LINK, "and those that lead out of the drive");
    check(GetFileAttributesA("A\\sub") == 0x10 && GetFileAttributesA("A\\plain.txt") == 0x20 && GetFileAttributesA("A\\dir\\one.txt") == 0x20, "what isn't a link isn't told as one");
    check(GetFileAttributesExA("A\\file", GetFileExInfoStandard, &x) && x.dwFileAttributes == FILE_LINK && !x.nFileSizeLow, "GetFileAttributesEx tells of the link");
    check(found("A\\dir", &d) == FOLDER_LINK && d.dwReserved0 == IO_REPARSE_TAG_SYMLINK, "FindFirstFile has the tag");
    check(found("A\\plain.txt", &d) == 0x20 && !d.dwReserved0 && d.nFileSizeLow == 5, "and none for a plain file");
    check(found("A\\dir\\one.t*", &d) == 0x20 && d.nFileSizeLow == 6, "a search goes through a link in its folder");
    int all = 0, marked = 0;
    h = FindFirstFileA("A\\*", &d);
    do { all++; if (d.dwFileAttributes & 0x400 && d.dwReserved0 == IO_REPARSE_TAG_SYMLINK && !d.nFileSizeLow) marked++; } while (FindNextFileA(h, &d));
    FindClose(h);
    check(all == 9 && marked == 5, "a listing has all links, also those that lead nowhere");
    static const char *const names = " dir file lost out outfile ";
    static const struct { int class, restart, name, tag; const char *what; } lists[] = {
        {FileIdBothDirectoryInfo, FileIdBothDirectoryRestartInfo, 104, 64, "FileIdBothDirectoryInfo"}, {FileFullDirectoryInfo, FileFullDirectoryRestartInfo, 68, 64, "FileFullDirectoryInfo"},
        {FileIdExtdDirectoryInfo, FileIdExtdDirectoryRestartInfo, 88, 68, "FileIdExtdDirectoryInfo"}};
    for (int k = 0; k < 3; k++) check(listed("A", 0, lists[k].class, lists[k].restart, lists[k].name, lists[k].tag, names, &right) == 9 && right, lists[k].what);
    check(listed("A\\dir", 0, lists[0].class, lists[0].restart, 104, 64, "", &right) > 3 && right, "a folder that was opened through a link has its files");
    check(listed("A\\dir", FILE_FLAG_OPEN_REPARSE_POINT, lists[0].class, lists[0].restart, 104, 64, "", &right) == 0 && right, "a link itself has none");
    // What opening goes to: the target, or the link if it is asked for.
    check(has("A\\file", "canary") && has("A\\dir\\deep\\two.txt", "canary"), "files are read through links");
    h = by("A\\dir", 0, FILE_FLAG_BACKUP_SEMANTICS);
    check(GetFileInformationByHandle(h, &i) && i.dwFileAttributes == 0x10 && GetFileInformationByHandleEx(h, FileAttributeTagInfo, &t, sizeof t) && t.FileAttributes == 0x10 && !t.ReparseTag, "a handle through a link is the folder's");
    check(!DeviceIoControl(h, FSCTL_GET_REPARSE_POINT, NULL, 0, b, sizeof b, &n, NULL) && GetLastError() == ERROR_NOT_A_REPARSE_POINT, "which is no reparse point");
    CloseHandle(h);
    for (int k = 0; k < 4; k++) {
        static const char *const which[] = {"A\\dir", "A\\file", "A\\lost", "A\\out"};
        DWORD bits = k == 0 || k == 3 ? FOLDER_LINK : FILE_LINK;
        h = by(which[k], 0, ITSELF);
        check(h != INVALID_HANDLE_VALUE && GetFileInformationByHandle(h, &i) && i.dwFileAttributes == bits && !i.nFileSizeLow && GetFileInformationByHandleEx(h, FileAttributeTagInfo, &t, sizeof t)
            && t.FileAttributes == bits && t.ReparseTag == IO_REPARSE_TAG_SYMLINK && GetFileType(h) == FILE_TYPE_DISK, which[k]);
        CloseHandle(h);
    }
    h = by("A\\file", GENERIC_READ | GENERIC_WRITE, ITSELF);
    check(ReadFile(h, b, 4, &n, NULL) ? n == 0 : GetLastError() == ERROR_HANDLE_EOF, "a link itself has nothing to read");
    check(!WriteFile(h, b, 4, &n, NULL), "and isn't written to");
    CloseHandle(h);
    check(by("A\\out", 0, FILE_FLAG_BACKUP_SEMANTICS) == INVALID_HANDLE_VALUE && by("A\\outfile", GENERIC_READ, 0) == INVALID_HANDLE_VALUE && by("A\\out\\far.txt", GENERIC_READ, 0) == INVALID_HANDLE_VALUE, "nothing goes out of the drive");
    check(by("A\\lost", GENERIC_READ, 0) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND, "what a link leads to may be missing");
    // Where one leads.
    h = by("A\\dir\\one.txt", 0, 0);
    check(GetFinalPathNameByHandleA(h, path, sizeof path, 0) && ends(path, "\\safe\\one.txt") && !strstr(path, "\\A\\"), "the final path is the target's");
    check(GetFinalPathNameByHandleA(h, path, sizeof path, FILE_NAME_OPENED) && ends(path, "\\A\\dir\\one.txt"), "the opened one is the one that was given");
    CloseHandle(h);
    h = by("A\\file", 0, ITSELF);
    check(GetFinalPathNameByHandleA(h, path, sizeof path, 0) && ends(path, "\\A\\file"), "a link itself has its own path");
    CloseHandle(h);
    WCHAR *text = (WCHAR *)(b + 20);
    check(reparse("A\\dir", sizeof b, b, &n) && *(DWORD *)b == IO_REPARSE_TAG_SYMLINK && *(WORD *)(b + 4) == n - 8 && *(DWORD *)(b + 16) == 1 && *(WORD *)(b + 10) == 14
        && !memcmp(text + *(WORD *)(b + 8) / 2, L"..\\safe", 14) && !memcmp(text + *(WORD *)(b + 12) / 2, L"..\\safe", 14), "FSCTL_GET_REPARSE_POINT tells where a link leads");
    check(!reparse("A\\dir", 4, b, &n) && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "and wants room for its head");
    check(!reparse("A\\dir", 16, b, &n) && GetLastError() == ERROR_MORE_DATA && n == 16, "and gives what there is room for");
    check(!reparse("A\\out", sizeof b, b, &n) && GetLastError() == ERROR_ACCESS_DENIED, "but not where the person's own files are");
    check(!reparse("A\\sub", sizeof b, b, &n) && GetLastError() == ERROR_NOT_A_REPARSE_POINT, "a folder is no reparse point");
    // Attributes are the link's own.
    check(SetFileAttributesA("A\\dir", FILE_ATTRIBUTE_HIDDEN) && GetFileAttributesA("A\\dir") == (FOLDER_LINK | 2) && SetFileAttributesA("A\\file", FILE_ATTRIBUTE_READONLY), "a link is hidden by itself");
    safe("its attributes");
    // A linked folder is used as any other, as a library of games on another place is.
    SetFileAttributesA("A\\dir", FILE_ATTRIBUTE_NORMAL);
    check(CreateDirectoryA("A\\dir\\game", NULL) && CopyFileA(self, "A\\dir\\game\\run.exe", FALSE) && GetFileAttributesA("safe\\game\\run.exe") == 0x20, "a program is installed through a link");
    PROCESS_INFORMATION p;
    STARTUPINFOA s = {sizeof s};
    n = 1000;
    if (CreateProcessA("A\\dir\\game\\run.exe", (char[]){"run child attributes safe"}, NULL, NULL, FALSE, 0, NULL, "A\\dir\\game", &s, &p)) { WaitForSingleObject(p.hProcess, 20000); GetExitCodeProcess(p.hProcess, &n); CloseHandle(p.hProcess); CloseHandle(p.hThread); }
    check(n == ERROR_FILE_NOT_FOUND, "and runs from there, in its own folder");
    check(CopyFileA("A\\plain.txt", "A\\dir\\game\\run.exe", FALSE) && has("safe\\game\\run.exe", "plain") && MoveFileA("A\\dir\\game\\run.exe", "A\\dir\\game\\old.exe") && DeleteFileA("A\\dir\\game\\old.exe")
        && RemoveDirectoryA("A\\dir\\game") && GetFileAttributesA("safe\\game") == INVALID_FILE_ATTRIBUTES, "and is updated and removed");
    safe("a program behind it");
    check(CopyFileA("A\\file", "A\\copy.txt", TRUE) && GetFileAttributesA("A\\copy.txt") == 0x20 && has("A\\copy.txt", "canary"), "a copy of a link is one of its target");
    check(CreateHardLinkA("A\\hard.txt", "A\\file", NULL) && GetFileAttributesA("A\\hard.txt") == 0x20 && DeleteFileA("A\\hard.txt"), "and so is a hard link");
    // Taking links away.
    FAILS(DeleteFileA("A\\dir"), ERROR_ACCESS_DENIED, "DeleteFile doesn't take a link to a folder");
    FAILS(RemoveDirectoryA("A\\file"), ERROR_DIRECTORY, "nor RemoveDirectory one to a file");
    check(RemoveDirectoryA("A\\dir\\") && GetFileAttributesA("A\\dir") == INVALID_FILE_ATTRIBUTES, "RemoveDirectory takes a link away, also with a separator at its end");
    check(DeleteFileA("A\\file") && DeleteFileA("A\\lost") && DeleteFileA("A\\outfile") && RemoveDirectoryA("A\\out") && RemoveDirectoryA("A\\sub\\again"), "and DeleteFile the others");
    check(found("A\\*", &d) != INVALID_FILE_ATTRIBUTES && RemoveDirectoryA("A\\sub"), "the folders that they were in are empty then");
    safe("RemoveDirectory and DeleteFile");
    // Moving.
    check(MoveFileA("B\\dir", "B\\moved") && GetFileAttributesA("B\\moved") == FOLDER_LINK && GetFileAttributesA("B\\dir") == INVALID_FILE_ATTRIBUTES, "a link moves itself");
    FAILS(MoveFileA("B\\file", "safe\\one.txt"), ERROR_ALREADY_EXISTS, "and isn't the same file as its target");
    check(CopyFileA("B\\plain.txt", "B\\new.txt", FALSE) && MoveFileExA("B\\new.txt", "B\\file", MOVEFILE_REPLACE_EXISTING) && GetFileAttributesA("B\\file") == 0x20, "a file that replaces a link leaves the target");
    safe("moving");
    // Handles: `own` leads to own.txt beside it.
    FILE_DISPOSITION_INFO gone = {TRUE};
    h = by("B\\moved", DELETE, ITSELF);
    check(SetFileInformationByHandle(h, FileDispositionInfo, &gone, sizeof gone) && CloseHandle(h) && GetFileAttributesA("B\\moved") == INVALID_FILE_ATTRIBUTES, "a link that was opened itself goes with its handle");
    CloseHandle(by("B\\sub\\again", DELETE, ITSELF | FILE_FLAG_DELETE_ON_CLOSE));
    check(GetFileAttributesA("B\\sub\\again") == INVALID_FILE_ATTRIBUTES, "and with FILE_FLAG_DELETE_ON_CLOSE");
    safe("handles of links");
    CloseHandle(by("B\\own", DELETE, FILE_FLAG_DELETE_ON_CLOSE));
    check(GetFileAttributesA("B\\own.txt") == INVALID_FILE_ATTRIBUTES && GetFileAttributesA("B\\own") == FILE_LINK, "without the flag for links it is the target that goes");
    // Whole folders.
    check(all_gone("B") && all_gone("C") && GetFileAttributesA("C") == INVALID_FILE_ATTRIBUTES, "a program takes a folder with links away");
    safe("a program's own way");
    check(!shell(FO_DELETE, "D", NULL) && GetFileAttributesA("D") == INVALID_FILE_ATTRIBUTES, "SHFileOperation deletes a folder with links");
    check(!shell(FO_DELETE, "E\\dir", NULL) && GetFileAttributesA("E\\dir") == INVALID_FILE_ATTRIBUTES && GetFileAttributesA("E\\sub") == 0x10, "and a link alone");
    safe("SHFileOperation");
    check(!shell(FO_MOVE, "E", "E2") && GetFileAttributesA("E2\\sub\\again") == FOLDER_LINK && GetFileAttributesA("E") == INVALID_FILE_ATTRIBUTES, "links move with their folder");
    shell(FO_COPY, "E2\\sub", "E3");
    check(GetFileAttributesA("E3\\again") == 0x10 && has("E3\\again\\deep\\two.txt", "canary"), "a copy has the files that a link leads to");
    check(shell(FO_COPY, "round", "E4") != 0 && has("E4\\r.txt", "round") && GetFileAttributesA("E4\\self") == INVALID_FILE_ATTRIBUTES, "and ends where a link leads back");
    safe("copying");
    check(CreateDirectoryA("J", NULL) && CreateDirectoryA("J\\again", NULL) && !shell(FO_MOVE, "E2\\sub\\again", "J") && has("J\\again\\deep\\two.txt", "canary") && GetFileAttributesA("E2\\sub\\again") == INVALID_FILE_ATTRIBUTES,
        "a link that moves onto a folder leaves copies there");
    safe("moving onto a folder");
    check(!system("rd /s /q F") && GetFileAttributesA("F") == INVALID_FILE_ATTRIBUTES, "rd /s");
    check(!system("rd /s /q G\\dir") && GetFileAttributesA("G\\dir") == INVALID_FILE_ATTRIBUTES && !system("rd G\\out"), "rd of a link");
    safe("rd");
    check(!system("del /s /q G\\*.txt >nul") && GetFileAttributesA("G\\plain.txt") == INVALID_FILE_ATTRIBUTES && GetFileAttributesA("G\\sub\\again") == FOLDER_LINK, "del /s");
    safe("del /s");
    HRESULT WINAPI (*node)(LPCSTR, DWORD) = (void *)GetProcAddress(LoadLibraryA("advpack.dll"), "DelNode");
    GetFullPathNameA("H", sizeof path, path, NULL);
    snprintf(line, sizeof line, "%s\\dir", path);
    check(node(line, 0) == S_OK && GetFileAttributesA("H\\dir") == INVALID_FILE_ATTRIBUTES && node(path, 0) == S_OK && GetFileAttributesA("H") == INVALID_FILE_ATTRIBUTES, "DelNode");
    safe("DelNode");
    check(!system("xcopy /s /e /i /q /y round I2 >nul") && has("I2\\r.txt", "round") && GetFileAttributesA("I2\\self\\self") == INVALID_FILE_ATTRIBUTES, "xcopy ends too");
}

// On C:, whose files are the container's before the system's: links that run.sh puts there after `make`. Mast's own, of which its Mono
// has some, are no links to a program.
static void links_of_c(int make) {
    WIN32_FIND_DATAA d;
    BYTE b[512];
    DWORD n;
    WCHAR *text = (WCHAR *)(b + 20);
    if (make) {
        CreateDirectoryA("C:\\linked", NULL);
        check(CreateDirectoryA("C:\\linked\\safe", NULL) && CopyFileA("safe\\one.txt", "C:\\linked\\safe\\one.txt", FALSE) && GetFileAttributesA("C:\\Windows\\win.ini") == 0x20, "a folder on C:");
        return;
    }
    check(GetFileAttributesA("C:\\linked\\dir") == FOLDER_LINK && has("C:\\linked\\dir\\one.txt", "canary"), "a link on C:");
    check(reparse("C:\\linked\\whole", sizeof b, b, &n) && !*(DWORD *)(b + 16) && *(WORD *)(b + 10) == 36 && !memcmp(text + *(WORD *)(b + 8) / 2, L"\\??\\C:\\linked\\safe", 36)
        && *(WORD *)(b + 14) == 28 && !memcmp(text + *(WORD *)(b + 12) / 2, L"C:\\linked\\safe", 28), "one with a whole path in the drive says so");
    check(GetFileAttributesA("C:\\Windows\\win.ini") == FILE_LINK && has("C:\\Windows\\win.ini", "canary"), "a link in place of a file of the system's");
    check(DeleteFileA("C:\\Windows\\win.ini") && GetFileAttributesA("C:\\Windows\\win.ini") == INVALID_FILE_ATTRIBUTES, "and the system's doesn't show when it goes");
    HANDLE f = FindFirstFileA("C:\\Windows\\Mono\\lib\\mono\\4.5\\*.dll", &d);
    if (f != INVALID_HANDLE_VALUE) {
        int plain = 1;
        do { if (d.dwFileAttributes & 0x400 || !d.nFileSizeLow) plain = 0; } while (FindNextFileA(f, &d));
        FindClose(f);
        check(plain, "the links of Mast's own system files look like files");
    }
    check(!shell(FO_DELETE, "C:\\linked\\dir", NULL) && !system("rd /s /q C:\\linked\\whole") && has("C:\\linked\\safe\\one.txt", "canary") && all_gone("C:\\linked"), "links on C: go themselves");
}

int main(int argc, char **argv) {
    if (argc > 3 && !strcmp(argv[1], "child")) return child(argv[2], argv[3]);
    char folder[MAX_PATH], name[MAX_PATH];
    GetModuleFileNameA(NULL, self, sizeof self);
    if (argc > 1 && !strcmp(argv[1], "links")) {
        setvbuf(stdout, NULL, _IONBF, 0);
        if (argc > 2) links_of_c(!strcmp(argv[2], "make")); else links();
        printf("links and %d-bit processes: %d checks, %d wrong\n", (int)(8 * sizeof(void *)), checks, wrong);
        return wrong != 0;
    }
    GetTempPathA(sizeof folder, folder);
    snprintf(name, sizeof name, "%sfiles%lu.dat", folder, GetCurrentProcessId());
    setvbuf(stdout, NULL, _IONBF, 0);
    sharing(name);
    locks(name);
    views(name);
    overlapped(name);
    first_writers();
    visitors(0);
    visitors(FILE_FLAG_OVERLAPPED);
    messages();
    told(folder);
    check(DeleteFileA(name), "nothing has it any more");
    printf("files of %d-bit processes: %d checks, %d wrong\n", (int)(8 * sizeof(void *)), checks, wrong);
    return wrong != 0;
}
