// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Files between processes and between handles: sharing modes, locks of ranges, and that both go with a process that is killed.
// What is expected is from the pages of CreateFileW, LockFile, LockFileEx, UnlockFile and _locking, and from MS-FSA.
#include <windows.h>
#include <stdio.h>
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
    check(DeleteFileA(name), "nothing has it any more");
    printf("files of %d-bit processes: %d checks, %d wrong\n", (int)(8 * sizeof(void *)), checks, wrong);
    return wrong != 0;
}
