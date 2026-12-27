// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/gui/afar.c: a thread draws a layered window of another one, which waits for it and looks for no messages. WPF does so with its
// menus, tips and lists. Nothing is shown. The exit code is how many checks failed.

#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>

static int failed, sizes, moves, size_said, place_said;
static HWND w;
#define CHECK(x) ((x) ? (void)0 : (void)(printf("FAIL line %d: %s\n", __LINE__, #x), failed++))

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_SIZE) sizes++, size_said = (int)b;
    if (m == WM_MOVE) moves++, place_said = (int)b;
    return DefWindowProcW(h, m, a, b);
}
static BOOL picture(int x, int y, int cx, int cy, BOOL indirect) {
    BITMAPINFO i = {{sizeof i.bmiHeader, cx, -cy, 1, 32}};
    DWORD *px;
    HDC d = CreateCompatibleDC(NULL);
    HBITMAP b = CreateDIBSection(d, &i, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    HGDIOBJ old = SelectObject(d, b);
    for (int n = 0; n < cx * cy; n++) px[n] = 0x80800000;
    POINT to = {x, y}, from = {0, 0};
    SIZE size = {cx, cy};
    BLENDFUNCTION f = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UPDATELAYEREDWINDOWINFO all = {sizeof all, NULL, &to, &size, d, &from, 0, &f, ULW_ALPHA, NULL};
    BOOL r = indirect ? UpdateLayeredWindowIndirect(w, &all) : UpdateLayeredWindow(w, NULL, &to, &size, d, &from, 0, &f, ULW_ALPHA);
    SelectObject(d, old), DeleteObject(b), DeleteDC(d);
    return r;
}
static DWORD WINAPI draws(void *how) {
    RECT r;
    switch ((INT_PTR)how) {
    case 0: return picture(40, 50, 120, 80, FALSE);
    case 1: return picture(60, 70, 90, 200, TRUE);
    case 2: return picture(60, 70, 90, 200, TRUE);
    case 3: return SetWindowPos(w, HWND_TOPMOST, 10, -20, 30, 40, SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    default: { HDC d = GetDC(w); BOOL ok = d && GetClientRect(w, &r) && InvalidateRect(w, NULL, FALSE) && SetLayeredWindowAttributes(w, 0, 200, LWA_ALPHA); ReleaseDC(w, d); return ok; }
    }
}
static BOOL waits(INT_PTR how) {
    DWORD code = 0;
    HANDLE t = CreateThread(NULL, 0, draws, (void *)how, 0, NULL);
    BOOL in_time = WaitForSingleObject(t, 5000) == WAIT_OBJECT_0;
    if (!in_time) { printf("FAIL: way %d waits for the window's thread\n", (int)how); ExitProcess(100); }
    GetExitCodeThread(t, &code), CloseHandle(t);
    return code != 0;
}
static BOOL is_at(int x, int y, int cx, int cy) {
    RECT r, c;
    GetWindowRect(w, &r), GetClientRect(w, &c);
    if (r.left == x && r.top == y && r.right == x + cx && r.bottom == y + cy && c.right == cx && c.bottom == cy) return TRUE;
    printf("  is at %ld,%ld to %ld,%ld, inside %ldx%ld\n", r.left, r.top, r.right, r.bottom, c.right, c.bottom);
    return FALSE;
}
static void looks(void) { MSG m; while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m); }

int main(void) {
    WNDCLASSW c = {.lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"Afar"};
    RegisterClassW(&c);
    w = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"Afar", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, c.hInstance, NULL);
    CHECK(w), looks(), sizes = moves = 0;
    CHECK(waits(0)), CHECK(is_at(40, 50, 120, 80)), CHECK(sizes == 0 && moves == 0);
    looks(), CHECK(sizes == 1 && size_said == MAKELONG(120, 80)), CHECK(moves == 1 && place_said == MAKELONG(40, 50));
    CHECK(waits(1)), CHECK(is_at(60, 70, 90, 200)), looks(), CHECK(sizes == 2 && moves == 2);
    // The same again changes nothing.
    CHECK(waits(2)), CHECK(is_at(60, 70, 90, 200)), looks(), CHECK(sizes == 2 && moves == 2);
    CHECK(waits(3)), CHECK(is_at(60, 70, 90, 200)), looks(), CHECK(is_at(10, -20, 30, 40)), CHECK(GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TOPMOST);
    CHECK(waits(4));
    DestroyWindow(w);
    printf("a window drawn from afar: %d failed\n", failed);
    return failed;
}
