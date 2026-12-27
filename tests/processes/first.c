// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/processes/first.c: a program that has no window, and knows the screen's size, looks for messages. What games do before they make
// their window, each way in a process of its own, since the first call of any kind is what is tested. The exit code is 0 if all is well.

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static int looks(int how) {
    MSG m;
    if (how & 8 ? !GetSystemMetrics(SM_CYSCREEN) : !GetSystemMetrics(SM_CXSCREEN)) return 1;
    switch (how & 7) {
    case 0: return PeekMessageW(&m, NULL, 0, 0, PM_REMOVE) ? 2 : 0;
    case 1: return PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE) ? 2 : 0;
    case 2: return MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT) == WAIT_TIMEOUT ? 0 : 3;
    case 3: PostThreadMessageW(GetCurrentThreadId(), WM_APP, 5, 6); return GetMessageW(&m, NULL, 0, 0) == 1 && m.message == WM_APP && m.wParam == 5 && m.lParam == 6 ? 0 : 4;
    case 4: PostThreadMessageW(GetCurrentThreadId(), WM_APP, 0, 0); return WaitMessage() ? 0 : 5;
    case 5: return GetQueueStatus(QS_ALLINPUT) ? 6 : 0;
    case 6: return GetInputState() ? 7 : 0;
    default: PostQuitMessage(9); return GetMessageW(&m, NULL, 0, 0) == 0 && m.wParam == 9 ? 0 : 8;
    }
}

int main(int argc, char **argv) {
    if (argc > 1) return looks(atoi(argv[1]));
    int failed = 0;
    for (int how = 0; how < 16; how++) {
        char own[MAX_PATH], line[MAX_PATH + 16];
        GetModuleFileNameA(NULL, own, sizeof own);
        snprintf(line, sizeof line, "\"%s\" %d", own, how);
        STARTUPINFOA start = {sizeof start};
        PROCESS_INFORMATION is;
        DWORD code = 99;
        if (CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &start, &is)) {
            WaitForSingleObject(is.hProcess, 20000);
            GetExitCodeProcess(is.hProcess, &code);
            CloseHandle(is.hThread), CloseHandle(is.hProcess);
        }
        if (code) printf("messages before a window, way %d: FAILED with %lx\n", how, code), failed++;
    }
    printf("messages before a window: %d of 16 ways failed\n", failed);
    return failed != 0;
}
