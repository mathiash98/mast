// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/webview/frame.c: the web browser control in a window of its own that is smaller than the control, or away from it, as programs with
// DuiLib have it: the page ends where that window does, and what the program draws below it, its buttons, stays to be seen. The host says
// where the page is, see run.sh; here is the window alone, hidden.

#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <ole2.h>
#include <exdisp.h>
#include <stdio.h>

static HWND window, inner;
static RECT place;

static HRESULT STDMETHODCALLTYPE query(IOleInPlaceSite *t, REFIID i, void **to);
static ULONG STDMETHODCALLTYPE hold(IOleInPlaceSite *t) { (void)t; return 2; }
static HRESULT STDMETHODCALLTYPE get_window(IOleInPlaceSite *t, HWND *h) { (void)t; *h = inner; return S_OK; }
static HRESULT STDMETHODCALLTYPE help(IOleInPlaceSite *t, BOOL on) { (void)t, (void)on; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE fine(IOleInPlaceSite *t) { (void)t; return S_OK; }
static HRESULT STDMETHODCALLTYPE context(IOleInPlaceSite *t, IOleInPlaceFrame **f, IOleInPlaceUIWindow **d, RECT *at, RECT *clip, OLEINPLACEFRAMEINFO *n) {
    (void)t;
    *f = NULL, *d = NULL, *at = *clip = place, n->fMDIApp = FALSE, n->hwndFrame = window, n->haccel = NULL, n->cAccelEntries = 0;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE scroll(IOleInPlaceSite *t, SIZE by) { (void)t, (void)by; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE moved(IOleInPlaceSite *t, const RECT *to) { (void)t, (void)to; return S_OK; }
static IOleInPlaceSiteVtbl table = {query, hold, hold, get_window, help, fine, fine, fine, context, scroll, help, fine, fine, fine, moved};
static IOleInPlaceSite site = {&table};
static HRESULT STDMETHODCALLTYPE save(IOleClientSite *t) { (void)t; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE moniker(IOleClientSite *t, DWORD a, DWORD w, IMoniker **m) { (void)t, (void)a, (void)w; *m = NULL; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE container(IOleClientSite *t, IOleContainer **c) { (void)t; *c = NULL; return E_NOINTERFACE; }
static HRESULT STDMETHODCALLTYPE shows(IOleClientSite *t, BOOL on) { (void)t, (void)on; return S_OK; }
static IOleClientSiteVtbl outer_table = {(void *)query, (void *)hold, (void *)hold, save, moniker, container, (void *)fine, shows, (void *)fine};
static IOleClientSite outer = {&outer_table};
static HRESULT STDMETHODCALLTYPE query(IOleInPlaceSite *t, REFIID i, void **to) {
    (void)t;
    *to = IsEqualIID(i, &IID_IUnknown) || IsEqualIID(i, &IID_IOleClientSite) ? (void *)&outer : IsEqualIID(i, &IID_IOleInPlaceSite) || IsEqualIID(i, &IID_IOleWindow) ? (void *)&site : NULL;
    return *to ? S_OK : E_NOINTERFACE;
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) { return m == WM_NCCALCSIZE ? 0 : DefWindowProcW(h, m, w, l); }
static void wait(void) {
    MSG m;
    DWORD start = GetTickCount();
    while (GetTickCount() - start < 700) { while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(20); }
}

int main(void) {
    WNDCLASSW c = {.lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"Frame"}, d = {.lpfnWndProc = DefWindowProcW, .hInstance = c.hInstance, .lpszClassName = L"Inner"};
    RegisterClassW(&c), RegisterClassW(&d), OleInitialize(NULL);
    window = CreateWindowExW(0, L"Frame", L"Agreement", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 100, 100, 720, 500, NULL, NULL, c.hInstance, NULL);
    inner = CreateWindowExW(0, L"Inner", NULL, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 24, 69, 696, 344, window, NULL, c.hInstance, NULL);
    IOleObject *o;
    IOleInPlaceObject *p;
    // The control is told its place in the outer window, though it is in the inner one.
    SetRect(&place, 24, 69, 720, 413);
    if (CoCreateInstance(&CLSID_WebBrowser, NULL, CLSCTX_ALL, &IID_IOleObject, (void **)&o) || IOleObject_SetClientSite(o, &outer) || IOleObject_DoVerb(o, OLEIVERB_INPLACEACTIVATE, NULL, &outer, 0, window, &place)
        || IOleObject_QueryInterface(o, &IID_IOleInPlaceObject, (void **)&p)) { printf("no control\n"); return 1; }
    IWebBrowser2 *b;
    VARIANT none;
    BSTR url = SysAllocString(L"about:blank");
    VariantInit(&none);
    IOleObject_QueryInterface(o, &IID_IWebBrowser2, (void **)&b), IWebBrowser2_Navigate(b, url, &none, &none, &none, &none);
    wait();
    RECT right = {0, 0, 696, 344};
    IOleInPlaceObject_SetObjectRects(p, &right, &right), wait();
    SetRect(&right, -10, 0, 700, 600), IOleInPlaceObject_SetObjectRects(p, &right, &right), wait();
    MoveWindow(inner, 24, 69, 300, 200, TRUE), wait();
    MoveWindow(inner, 24, 800, 300, 200, TRUE), wait();
    IOleObject_Close(o, OLECLOSE_NOSAVE);
    return 0;
}
