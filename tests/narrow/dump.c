// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// MiniDumpWriteDump of the process itself, with the stacks of all of its threads, and, as crash handlers do, of another one whose exception's pointers are in that process. What it
// prints is the same for 32-bit and 64-bit programs, see dump.txt.
#include <windows.h>
#include <dbghelp.h>

void *memset(void *to, int value, size_t n) { volatile char *p = to; while (n--) *p++ = (char)value; return to; }

static HANDLE out;
static void say(const char *format, ...) {
    char text[600];
    DWORD did;
    va_list list;
    va_start(list, format);
    int n = wvsprintfA(text, format, list);
    va_end(list);
    WriteFile(out, text, n, &did, NULL);
}
// A view of the dump, which is memory that no dump of private memory or data has.
static BYTE *file;
static ULONG64 file_size;
static void look(HANDLE f) {
    if (file) UnmapViewOfFile(file);
    HANDLE m = CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL);
    file = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    file_size = GetFileSize(f, NULL);
    CloseHandle(m);
}
static void *stream(DWORD kind) {
    MINIDUMP_HEADER *h = (MINIDUMP_HEADER *)file;
    MINIDUMP_DIRECTORY *d = (MINIDUMP_DIRECTORY *)(file + h->StreamDirectoryRva);
    for (DWORD i = 0; i < h->NumberOfStreams; i++) if (d[i].StreamType == kind) return file + d[i].Location.Rva;
    return NULL;
}
// The dump's copy of memory, or NULL if it has none of it.
static BYTE *copy_of(ULONG64 at) {
    MINIDUMP_MEMORY_LIST *l = stream(MemoryListStream);
    for (DWORD i = 0; l && i < l->NumberOfMemoryRanges; i++) {
        MINIDUMP_MEMORY_DESCRIPTOR *d = &l->MemoryRanges[i];
        if (at >= d->StartOfMemoryRange && at < d->StartOfMemoryRange + d->Memory.DataSize) return file + d->Memory.Rva + (DWORD)(at - d->StartOfMemoryRange);
    }
    MINIDUMP_MEMORY64_LIST *w = stream(Memory64ListStream);
    ULONG64 from = w ? w->BaseRva : 0;
    for (DWORD i = 0; w && i < (DWORD)w->NumberOfMemoryRanges; i++) {
        MINIDUMP_MEMORY_DESCRIPTOR64 *d = &w->MemoryRanges[i];
        if (at >= d->StartOfMemoryRange && at < d->StartOfMemoryRange + d->DataSize) return from + (at - d->StartOfMemoryRange) < file_size ? file + (SIZE_T)(from + (at - d->StartOfMemoryRange)) : NULL;
        from += d->DataSize;
    }
    return NULL;
}
static MINIDUMP_THREAD *thread_of(DWORD id) {
    MINIDUMP_THREAD_LIST *l = stream(ThreadListStream);
    for (DWORD i = 0; l && i < l->NumberOfThreads; i++) if (l->Threads[i].ThreadId == id) return &l->Threads[i];
    return NULL;
}
static HANDLE stop;
// The file before has a view, so that each has its own.
static WCHAR name[] = L"test0.dmp";
static volatile LONG running, ticks;
static ULONG_PTR marks[3];
static DWORD ids[3];
static int written = 77;
// Each has a number on its stack. The third never waits, so that it only stands still if it is made to.
static DWORD WINAPI worker(void *which) {
    volatile DWORD mark[4] = { 0xABCD0000 + (DWORD)(ULONG_PTR)which, 1, 2, 3 };
    marks[(ULONG_PTR)which] = (ULONG_PTR)mark;
    InterlockedIncrement(&running);
    if ((ULONG_PTR)which == 2) while (WaitForSingleObject(stop, 0) == WAIT_TIMEOUT) InterlockedIncrement(&ticks);
    WaitForSingleObject(stop, 20000);
    return mark[0];
}
static BOOL CALLBACK without_second(void *parameter, const PMINIDUMP_CALLBACK_INPUT in, PMINIDUMP_CALLBACK_OUTPUT told) {
    (void)told;
    if (in->CallbackType == IncludeThreadCallback && in->IncludeThread.ThreadId == ids[1]) { ++*(int *)parameter; return FALSE; }
    return TRUE;
}
// What a dump of the type has of three threads, of data and of the heap, and what the program put in itself.
static void stacks(const char *what, MINIDUMP_TYPE type, BOOL callback) {
    static const char note[] = "a note of the program's own";
    int asked = 0;
    name[4]++;
    MINIDUMP_USER_STREAM own = { 0x10001, sizeof note, (void *)note };
    MINIDUMP_USER_STREAM_INFORMATION more = { 1, &own };
    MINIDUMP_CALLBACK_INFORMATION choose = { without_second, &asked };
    DWORD *heap = HeapAlloc(GetProcessHeap(), 0, 4096), *volatile pointer = &heap[500];
    *pointer = 0x5EE5EE;
    HANDLE f = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    BOOL done = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f, type, NULL, &more, callback ? &choose : NULL);
    look(f);
    CloseHandle(f);
    say("%s: %d, stacks", what, done);
    for (int i = 0; i < 3; i++) {
        MINIDUMP_THREAD *t = thread_of(ids[i]);
        DWORD *mark = (DWORD *)copy_of(marks[i]);
        BOOL in = t && marks[i] >= t->Stack.StartOfMemoryRange && marks[i] < t->Stack.StartOfMemoryRange + t->Stack.Memory.DataSize;
        CONTEXT *c = t && t->ThreadContext.DataSize == sizeof(CONTEXT) ? (CONTEXT *)(file + t->ThreadContext.Rva) : NULL;
#ifdef _WIN64
        ULONG64 sp = c ? c->Rsp : 0;
#else
        ULONG64 sp = c ? c->Esp : 0;
#endif
        say(" %d", in && mark && *mark == 0xABCD0000 + (DWORD)i && copy_of(sp) != NULL && t->Teb != 0);
    }
    MINIDUMP_THREAD *mine = thread_of(GetCurrentThreadId());
    MINIDUMP_MODULE_LIST *m = stream(ModuleListStream);
    MINIDUMP_MISC_INFO *misc = stream(MiscInfoStream);
    MINIDUMP_MEMORY_INFO_LIST *all = stream(MemoryInfoListStream);
    char *text = stream(0x10001);
    int *data = type & MiniDumpWithIndirectlyReferencedMemory ? NULL : (int *)copy_of((ULONG_PTR)&written);
    DWORD *kept = (DWORD *)copy_of((ULONG_PTR)&heap[500]);
    say(", own %d, PDB %d, process %d, note %d, data %d, heap %d, map %d, left out %d\n", mine && copy_of((ULONG_PTR)&asked) != NULL, m->Modules[0].CvRecord.DataSize > 24 && *(DWORD *)(file + m->Modules[0].CvRecord.Rva) == 0x53445352,
        misc && misc->ProcessId == GetCurrentProcessId(), text && !lstrcmpA(text, note), data && *data == written, kept && *kept == 0x5EE5EE, all && all->NumberOfEntries > 10, asked);
    HeapFree(GetProcessHeap(), 0, heap);
}
static void dump(const char *what, HANDLE process, DWORD id, DWORD thread, EXCEPTION_POINTERS *pointers, BOOL client) {
    name[4]++;
    HANDLE f = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    MINIDUMP_EXCEPTION_INFORMATION e = { thread, pointers, client };
    BOOL done = MiniDumpWriteDump(process, id, f, MiniDumpNormal, &e, NULL, NULL);
    say("%s: %d", what, done);
    if (done) {
        look(f);
        MINIDUMP_EXCEPTION_STREAM *x = stream(ExceptionStream);
        MINIDUMP_MODULE_LIST *m = stream(ModuleListStream);
        MINIDUMP_THREAD *t = thread_of(thread);
        say(", code %x, thread right %d, parameter %d, modules %d, its stack %d", (DWORD)x->ExceptionRecord.ExceptionCode, x->ThreadId == thread, (DWORD)x->ExceptionRecord.ExceptionInformation[0], m->NumberOfModules != 0,
            t && t->Stack.Memory.DataSize > 64);
    }
    say("\n");
    CloseHandle(f);
}
static EXCEPTION_RECORD record;
static CONTEXT context;
static EXCEPTION_POINTERS pointers = { &record, &context };
void start(void) {
    out = GetStdHandle(STD_OUTPUT_HANDLE);
    WCHAR path[MAX_PATH];
    HANDLE ready = CreateEventW(NULL, TRUE, FALSE, L"mast dump ready"), end = CreateEventW(NULL, TRUE, FALSE, L"mast dump end");
    record.ExceptionCode = 0xC0000005;
    record.NumberParameters = 1;
    context.ContextFlags = CONTEXT_FULL;
    if (GetEnvironmentVariableW(L"DUMP_CHILD", path, MAX_PATH)) {
        // The other process: the same program with other values at the same places.
        record.ExceptionCode = 0xC0000094;
        record.ExceptionInformation[0] = 42;
        SetEvent(ready);
        WaitForSingleObject(end, 20000);
        ExitProcess(0);
    }
    stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE threads[3];
    for (ULONG_PTR i = 0; i < 3; i++) threads[i] = CreateThread(NULL, 0, worker, (void *)i, 0, &ids[i]);
    while (running < 3) Sleep(1);
    stacks("normal", MiniDumpNormal, FALSE);
    stacks("with data", MiniDumpWithDataSegs | MiniDumpWithFullMemoryInfo, FALSE);
    stacks("with what stacks point to", MiniDumpWithIndirectlyReferencedMemory, FALSE);
    stacks("with private memory", MiniDumpWithPrivateReadWriteMemory, TRUE);
    LONG before = ticks;
    Sleep(200);
    BOOL on = ticks != before;
    SetEvent(stop);
    say("they go on: %d, and end: %d\n", on, WaitForMultipleObjects(3, threads, TRUE, 20000) == WAIT_OBJECT_0);
    record.ExceptionInformation[0] = 1;
    dump("own", GetCurrentProcess(), GetCurrentProcessId(), GetCurrentThreadId(), &pointers, FALSE);
    SetEnvironmentVariableW(L"DUMP_CHILD", L"1");
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    GetModuleFileNameW(NULL, path, MAX_PATH);
    if (!CreateProcessW(path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { say("no child\n"); ExitProcess(1); }
    WaitForSingleObject(ready, 20000);
    // A program without ASLR is at the same place in both.
    dump("other", pi.hProcess, pi.dwProcessId, pi.dwThreadId, &pointers, TRUE);
    dump("nothing there", pi.hProcess, pi.dwProcessId, pi.dwThreadId, (EXCEPTION_POINTERS *)16, TRUE);
    SetEvent(end);
    WaitForSingleObject(pi.hProcess, 20000);
    ExitProcess(0);
}
