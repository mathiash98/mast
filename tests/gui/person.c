// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// What a person does to a window beside typing and clicking, see tests/gui/run.sh, whose script does it: sizes it while the program waits
// with MsgWaitForMultipleObjects, goes to another program with a key held, rests the pointer and takes it away, clicks right, and lets the Mac sleep.
#include <windows.h>
#include <stdio.h>

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    static int held;
    TRACKMOUSEEVENT t = { sizeof t, TME_HOVER | TME_LEAVE, w, 100 };
    switch (m) {
    case WM_SIZE: printf("size %dx%d\n", LOWORD(b), HIWORD(b)); break;
    case WM_KEYDOWN:
        if (a == VK_ESCAPE) PostQuitMessage(0);
        else held = printf("key %02X, down %d\n", (unsigned)a, GetAsyncKeyState('A') < 0);
        return 0;
    case WM_ACTIVATEAPP: if (a && held) printf("in front, A down %d %d\n", GetAsyncKeyState('A') < 0, GetKeyState('A') < 0); break;
    case WM_POWERBROADCAST: printf("power %d\n", (int)a); return TRUE;
    case WM_LBUTTONUP: TrackMouseEvent(&t); return 0;
    case WM_MOUSEHOVER: printf("hover %d %d\n", LOWORD(b), HIWORD(b)); return 0;
    case WM_MOUSELEAVE:
        t.dwFlags = TME_QUERY;
        TrackMouseEvent(&t);
        printf("leave, tracked %lx\n", t.dwFlags);
        return 0;
    case WM_CONTEXTMENU: {
        POINT p = { (short)LOWORD(b), (short)HIWORD(b) };
        ScreenToClient(w, &p);
        printf("menu %ld %ld\n", p.x, p.y);
        return 0;
    }
    }
    return DefWindowProcA(w, m, a, b);
}
int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    WNDCLASSA c = { .lpfnWndProc = proc, .lpszClassName = "Person" };
    RegisterClassA(&c);
    HWND w = CreateWindowA("Person", "Person", WS_OVERLAPPEDWINDOW, 100, 100, 400, 200, NULL, NULL, NULL, NULL);
    ShowWindow(w, SW_SHOW);
    for (;;) {
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) return 0;
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
        MsgWaitForMultipleObjects(0, NULL, FALSE, INFINITE, QS_ALLINPUT);
    }
}
