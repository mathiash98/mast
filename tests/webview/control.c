// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/webview/control.c [show]: a program with the web browser control in its window, as launchers and sign-in windows have it: a site, the
// control active in a part of the window, its events, a page from a file that the program just wrote, one that the program refuses, one
// that isn't there, a page that it writes itself, sizes, and the end. The window stays hidden, but with `show`. The exit code is how many
// checks failed.

#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <ole2.h>
#include <exdisp.h>
#include <exdispid.h>
#include <mshtml.h>
#include <stdio.h>

static int failed;
#define CHECK(x) ((x) ? (void)0 : (void)(printf("FAIL line %d: %s\n", __LINE__, #x), failed++))
DEFINE_GUID(EVENTS2, 0x34A715A0, 0x6587, 0x11D0, 0x92, 0x4A, 0x00, 0x20, 0xAF, 0xC7, 0xAC, 0x4D);

static const GUID nothing;
// mshtmhst.h's ICustomDoc, which not every compiler's headers have.
DEFINE_GUID(CUSTOM_DOC, 0x3050F3F0, 0x98B5, 0x11CF, 0xBB, 0x82, 0x00, 0xAA, 0x00, 0xBD, 0xCE, 0x0B);
typedef struct CustomDoc { struct { void *query, *hold; ULONG(STDMETHODCALLTYPE *let)(struct CustomDoc *); HRESULT(STDMETHODCALLTYPE *handler)(struct CustomDoc *, void *); } *table; } CustomDoc;

static HWND window;
static RECT area = {10, 20, 410, 320};
static LONG held = 1;
static int activated, deactivated;
static HRESULT site_ask(REFIID iid, void **to);

// The site.
static HRESULT STDMETHODCALLTYPE site_query(IOleClientSite *t, REFIID i, void **to) { (void)t; return site_ask(i, to); }
static ULONG STDMETHODCALLTYPE site_hold(IOleClientSite *t) { (void)t; return ++held; }
static ULONG STDMETHODCALLTYPE site_let(IOleClientSite *t) { (void)t; return --held; }
static HRESULT STDMETHODCALLTYPE site_save(IOleClientSite *t) { (void)t; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE site_moniker(IOleClientSite *t, DWORD a, DWORD w, IMoniker **m) { (void)t, (void)a, (void)w; *m = NULL; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE site_container(IOleClientSite *t, IOleContainer **c) { (void)t; *c = NULL; return E_NOINTERFACE; }
static HRESULT STDMETHODCALLTYPE site_show(IOleClientSite *t) { (void)t; return S_OK; }
static HRESULT STDMETHODCALLTYPE site_shows(IOleClientSite *t, BOOL on) { (void)t, (void)on; return S_OK; }
static IOleClientSiteVtbl site_table = {site_query, site_hold, site_let, site_save, site_moniker, site_container, site_show, site_shows, site_show};
static IOleClientSite site = {&site_table};

static HRESULT STDMETHODCALLTYPE in_query(IOleInPlaceSite *t, REFIID i, void **to) { (void)t; return site_ask(i, to); }
static ULONG STDMETHODCALLTYPE in_hold(IOleInPlaceSite *t) { (void)t; return ++held; }
static ULONG STDMETHODCALLTYPE in_let(IOleInPlaceSite *t) { (void)t; return --held; }
static HRESULT STDMETHODCALLTYPE in_window(IOleInPlaceSite *t, HWND *h) { (void)t; *h = window; return S_OK; }
static HRESULT STDMETHODCALLTYPE in_help(IOleInPlaceSite *t, BOOL on) { (void)t, (void)on; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE in_fine(IOleInPlaceSite *t) { (void)t; return S_OK; }
static HRESULT STDMETHODCALLTYPE in_active(IOleInPlaceSite *t) { (void)t; activated++; return S_OK; }
static HRESULT STDMETHODCALLTYPE in_over(IOleInPlaceSite *t) { (void)t; deactivated++; return S_OK; }
static HRESULT STDMETHODCALLTYPE in_context(IOleInPlaceSite *t, IOleInPlaceFrame **f, IOleInPlaceUIWindow **d, RECT *place, RECT *clip, OLEINPLACEFRAMEINFO *n) {
    (void)t;
    CHECK(n->cb == sizeof *n);
    *f = NULL, *d = NULL, *place = *clip = area, n->fMDIApp = FALSE, n->hwndFrame = window, n->haccel = NULL, n->cAccelEntries = 0;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE in_scroll(IOleInPlaceSite *t, SIZE by) { (void)t, (void)by; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE in_place(IOleInPlaceSite *t, const RECT *to) { (void)t, (void)to; return S_OK; }
static IOleInPlaceSiteVtbl in_table = {in_query, in_hold, in_let, in_window, in_help, in_fine, in_active, in_fine, in_context, in_scroll, in_help, in_over, in_fine, in_fine, in_place};
static IOleInPlaceSite in = {&in_table};

// The events.
static char order[4000];
static WCHAR done[600], titled[200], opened[600];
static int documents, errors, refuse, starts, ends;
static HRESULT STDMETHODCALLTYPE hear_query(IDispatch *t, REFIID i, void **to) {
    if (!IsEqualIID(i, &IID_IUnknown) && !IsEqualIID(i, &IID_IDispatch) && !IsEqualIID(i, &EVENTS2)) { *to = NULL; return E_NOINTERFACE; }
    *to = t, held++;
    return S_OK;
}
static ULONG STDMETHODCALLTYPE hear_hold(IDispatch *t) { (void)t; return ++held; }
static ULONG STDMETHODCALLTYPE hear_let(IDispatch *t) { (void)t; return --held; }
static HRESULT STDMETHODCALLTYPE hear_count(IDispatch *t, UINT *n) { (void)t; *n = 0; return S_OK; }
static HRESULT STDMETHODCALLTYPE hear_info(IDispatch *t, UINT i, LCID l, ITypeInfo **to) { (void)t, (void)i, (void)l; *to = NULL; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE hear_names(IDispatch *t, REFIID i, LPOLESTR *n, UINT c, LCID l, DISPID *to) { (void)t, (void)i, (void)n, (void)c, (void)l, (void)to; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE hear(IDispatch *t, DISPID id, REFIID i, LCID l, WORD f, DISPPARAMS *p, VARIANT *r, EXCEPINFO *e, UINT *w) {
    (void)t, (void)l, (void)r, (void)e, (void)w;
    CHECK(IsEqualIID(i, &nothing) && f == DISPATCH_METHOD && !p->cNamedArgs);
    VARIANT *a = p->rgvarg;
    switch (id) {
    case DISPID_BEFORENAVIGATE2:
        CHECK(p->cArgs == 7 && a[6].vt == VT_DISPATCH && a[5].vt == (VT_VARIANT | VT_BYREF) && a[5].pvarVal->vt == VT_BSTR && a[0].vt == (VT_BOOL | VT_BYREF) && !*a[0].pboolVal);
        strcat(order, "before ");
        if (refuse) *a[0].pboolVal = VARIANT_TRUE;
        break;
    case DISPID_NAVIGATECOMPLETE2: CHECK(p->cArgs == 2 && a[1].vt == VT_DISPATCH && a[0].pvarVal->vt == VT_BSTR); strcat(order, "navigated "); break;
    case DISPID_DOCUMENTCOMPLETE: CHECK(p->cArgs == 2); lstrcpynW(done, a[0].pvarVal->bstrVal, 600), documents++; strcat(order, "document "); break;
    case DISPID_NAVIGATEERROR: CHECK(p->cArgs == 5 && a[1].pvarVal->vt == VT_I4 && (DWORD)a[1].pvarVal->lVal == 0x800C0005); errors++; strcat(order, "error "); break;
    case DISPID_TITLECHANGE: CHECK(p->cArgs == 1 && a[0].vt == VT_BSTR); lstrcpynW(titled, a[0].bstrVal, 200); break;
    case DISPID_NEWWINDOW3: CHECK(p->cArgs == 5); lstrcpynW(opened, a[0].bstrVal, 600), *a[3].pboolVal = VARIANT_TRUE; break;
    case DISPID_DOWNLOADBEGIN: starts++; break;
    case DISPID_DOWNLOADCOMPLETE: ends++; break;
    }
    return S_OK;
}
static IDispatchVtbl hear_table = {hear_query, hear_hold, hear_let, hear_count, hear_info, hear_names, hear};
static IDispatch ears = {&hear_table};

static HRESULT site_ask(REFIID i, void **to) {
    *to = NULL;
    if (IsEqualIID(i, &IID_IUnknown) || IsEqualIID(i, &IID_IOleClientSite)) *to = &site;
    else if (IsEqualIID(i, &IID_IOleInPlaceSite) || IsEqualIID(i, &IID_IOleWindow)) *to = &in;
    else return E_NOINTERFACE;
    held++;
    return S_OK;
}

static BOOL wait_for(int *what, int least, DWORD most) {
    DWORD start = GetTickCount();
    while (*what < least && GetTickCount() - start < most) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) TranslateMessage(&m), DispatchMessageW(&m);
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
    }
    return *what >= least;
}
static int never;

static void file_of(const WCHAR *path, const char *text) {
    DWORD n;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CHECK(f != INVALID_HANDLE_VALUE && WriteFile(f, text, strlen(text), &n, NULL)), CloseHandle(f);
}
static HRESULT go(IWebBrowser2 *b, const WCHAR *to) {
    BSTR s = SysAllocString(to);
    VARIANT none;
    VariantInit(&none);
    HRESULT r = IWebBrowser2_Navigate(b, s, &none, &none, &none, &none);
    SysFreeString(s);
    return r;
}
static BOOL says(HRESULT r, BSTR s, const WCHAR *what) { BOOL same = r == S_OK && s && !lstrcmpW(s, what); if (!same) printf("%08lx %ls\n", r, s ? s : L"(none)"); SysFreeString(s); return same; }

int main(int argc, char **argv) {
    (void)argv;
    WCHAR page[MAX_PATH], other[MAX_PATH], folder[MAX_PATH];
    GetCurrentDirectoryW(MAX_PATH, folder);
    wsprintfW(page, L"%s\\Agreement of \x00DC.html", folder), wsprintfW(other, L"%s\\none.html", folder);
    file_of(page, "<html><head><meta charset=utf-8><title>The agreement</title></head><body style='background:#336699;color:white'><h1>Agreement</h1><p id=t>Text of it</p>"
        "<a href='https://example.invalid/more' target=_blank>More</a></body></html>");

    WNDCLASSW c = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"Host"};
    CHECK(RegisterClassW(&c));
    window = CreateWindowExW(0, L"Host", L"Agreement", WS_POPUP | WS_CLIPCHILDREN, 100, 100, 430, 340, NULL, NULL, c.hInstance, NULL);
    CHECK(window != NULL);
    if (argc > 1) ShowWindow(window, SW_SHOWNOACTIVATE);
    CHECK(OleInitialize(NULL) == S_OK);

    CLSID id;
    CHECK(CLSIDFromProgID(L"Shell.Explorer", &id) == S_OK && IsEqualCLSID(&id, &CLSID_WebBrowser));
    IOleControl *control = NULL;
    IOleObject *object = NULL;
    IWebBrowser2 *browser = NULL;
    IPersistStreamInit *persist = NULL;
    IOleInPlaceObject *place = NULL;
    IOleInPlaceActiveObject *active = NULL;
    IViewObject2 *view = NULL;
    IObjectWithSite *sited = NULL;
    IConnectionPointContainer *points = NULL;
    IConnectionPoint *point = NULL;
    IUnknown *one = NULL, *two = NULL;
    IDispatch *document = NULL;
    HRESULT r = CoCreateInstance(&CLSID_WebBrowser, NULL, CLSCTX_ALL, &IID_IOleControl, (void **)&control);
    CHECK(r == S_OK);
    if (r != S_OK) { printf("%08lx\n", r); return 1; }
    CHECK(IOleControl_QueryInterface(control, &IID_IOleObject, (void **)&object) == S_OK);
    CHECK(IOleControl_QueryInterface(control, &IID_IWebBrowser2, (void **)&browser) == S_OK);
    CHECK(IOleControl_QueryInterface(control, &IID_IUnknown, (void **)&one) == S_OK && IWebBrowser2_QueryInterface(browser, &IID_IUnknown, (void **)&two) == S_OK && one == two);
    void *none = &none;
    CHECK(IOleControl_QueryInterface(control, &IID_IOleInPlaceObjectWindowless, &none) == E_NOINTERFACE && !none);

    // The order of DuiLib's windows.
    DWORD misc = 0;
    CHECK(IOleObject_GetMiscStatus(object, DVASPECT_CONTENT, &misc) == S_OK && misc & OLEMISC_SETCLIENTSITEFIRST);
    CHECK(IOleObject_SetClientSite(object, &site) == S_OK);
    CHECK(IOleObject_QueryInterface(object, &IID_IPersistStreamInit, (void **)&persist) == S_OK && IPersistStreamInit_InitNew(persist) == S_OK);
    CHECK(IOleObject_SetHostNames(object, L"Host", NULL) == S_OK);
    CHECK(IWebBrowser2_get_Document(browser, &document) != S_OK && !document);
    CHECK(IOleObject_DoVerb(object, OLEIVERB_INPLACEACTIVATE, NULL, &site, 0, window, &area) == S_OK && activated == 1);
    CHECK(IOleControl_QueryInterface(control, &IID_IObjectWithSite, (void **)&sited) == S_OK && IObjectWithSite_SetSite(sited, (IUnknown *)&site) == S_OK);
    HWND child = NULL;
    RECT at;
    CHECK(IOleControl_QueryInterface(control, &IID_IOleInPlaceObject, (void **)&place) == S_OK && IOleInPlaceObject_GetWindow(place, &child) == S_OK && GetParent(child) == window);
    CHECK(GetWindowRect(child, &at) && at.right - at.left == 400 && at.bottom - at.top == 300);
    MapWindowPoints(NULL, window, (POINT *)&at, 2);
    CHECK(at.left == 10 && at.top == 20);
    CHECK(IOleControl_QueryInterface(control, &IID_IOleInPlaceActiveObject, (void **)&active) == S_OK && IOleInPlaceActiveObject_OnFrameWindowActivate(active, TRUE) == S_OK);
    CHECK(IOleControl_QueryInterface(control, &IID_IViewObject2, (void **)&view) == S_OK);
    CHECK(IWebBrowser2_QueryInterface(browser, &IID_IConnectionPointContainer, (void **)&points) == S_OK);
    CHECK(IConnectionPointContainer_FindConnectionPoint(points, &IID_IDataObject, &point) == CONNECT_E_NOCONNECTION && !point);
    CHECK(IConnectionPointContainer_FindConnectionPoint(points, &EVENTS2, &point) == S_OK && point);
    DWORD cookie = 0;
    CHECK(IConnectionPoint_Advise(point, (IUnknown *)&ears, &cookie) == S_OK && cookie);
    CHECK(IWebBrowser2_put_Silent(browser, VARIANT_TRUE) == S_OK);
    VARIANT_BOOL flag = 0;
    CHECK(IWebBrowser2_get_Silent(browser, &flag) == S_OK && flag == VARIANT_TRUE && IWebBrowser2_get_Visible(browser, &flag) == S_OK && flag == VARIANT_TRUE);

    // The page that the program wrote.
    CHECK(go(browser, page) == S_OK);
    READYSTATE state = 0;
    CHECK(IWebBrowser2_get_Busy(browser, &flag) == S_OK && flag && IWebBrowser2_get_ReadyState(browser, &state) == S_OK && state == READYSTATE_LOADING);
    CHECK(wait_for(&documents, 1, 30000));
    CHECK(!strcmp(order, "before navigated document ") && !lstrcmpiW(done, page) && starts == 1 && ends == 1);
    if (strcmp(order, "before navigated document ")) printf("%s\n", order);
    CHECK(IWebBrowser2_get_Busy(browser, &flag) == S_OK && !flag && IWebBrowser2_get_ReadyState(browser, &state) == S_OK && state == READYSTATE_COMPLETE);
    wait_for(&never, 1, 300);
    CHECK(!lstrcmpW(titled, L"The agreement"));
    BSTR text = NULL;
    r = IWebBrowser2_get_LocationName(browser, &text), CHECK(says(r, text, L"The agreement"));
    text = NULL, r = IWebBrowser2_get_LocationURL(browser, &text), CHECK(r == S_OK && !wcsncmp(text, L"file:///", 8)), SysFreeString(text);

    // Its document.
    IHTMLDocument2 *html = NULL;
    CustomDoc *custom = NULL;
    CHECK(IWebBrowser2_get_Document(browser, &document) == S_OK && document);
    CHECK(document && IDispatch_QueryInterface(document, &IID_IHTMLDocument2, (void **)&html) == S_OK);
    CHECK(document && IDispatch_QueryInterface(document, &CUSTOM_DOC, (void **)&custom) == S_OK && custom->table->handler(custom, NULL) == S_OK);
    text = NULL, r = IHTMLDocument2_get_title(html, &text), CHECK(says(r, text, L"The agreement"));
    text = NULL, r = IHTMLDocument2_get_readyState(html, &text), CHECK(says(r, text, L"complete"));

    // A link for a new window goes to the program, for scripts may click one.
    CHECK(go(browser, L"javascript:document.querySelector('a').click()") == S_OK);
    wait_for(&never, 1, 1000);
    if (opened[0]) CHECK(!lstrcmpW(opened, L"https://example.invalid/more"));
    else printf("no new window was asked for\n");

    // One that it refuses.
    order[0] = 0, refuse = 1;
    CHECK(go(browser, other) == S_OK);
    wait_for(&never, 1, 1500);
    CHECK(!strcmp(order, "before ") && documents == 1 && !errors);
    if (strcmp(order, "before ")) printf("%s\n", order);
    text = NULL, r = IWebBrowser2_get_LocationName(browser, &text), CHECK(says(r, text, L"The agreement"));
    refuse = 0;

    // One that isn't there.
    order[0] = 0;
    CHECK(go(browser, other) == S_OK && wait_for(&documents, 2, 30000));
    CHECK(errors == 1 && !lstrcmpiW(done, other));
    if (errors != 1) printf("%s\n", order);

    // What it writes itself, of which it hears nothing, and then a page again, with Navigate2.
    order[0] = 0;
    SAFEARRAY *list = SafeArrayCreateVector(VT_VARIANT, 0, 2);
    VARIANT *v;
    CHECK(SafeArrayAccessData(list, (void **)&v) == S_OK);
    v[0].vt = VT_BSTR, v[0].bstrVal = SysAllocString(L"<title>Written</title><body>by the "), v[1].vt = VT_BSTR, v[1].bstrVal = SysAllocString(L"program</body>");
    SafeArrayUnaccessData(list);
    CHECK(IHTMLDocument2_write(html, list) == S_OK && IHTMLDocument2_close(html) == S_OK);
    SafeArrayDestroy(list);
    wait_for(&never, 1, 1500);
    CHECK(!order[0] && !lstrcmpW(titled, L"Written"));
    if (order[0]) printf("%s\n", order);
    VARIANT to, empty;
    VariantInit(&empty), to.vt = VT_BSTR, to.bstrVal = SysAllocString(page);
    CHECK(IWebBrowser2_Navigate2(browser, &to, &empty, &empty, &empty, &empty) == S_OK && wait_for(&documents, 3, 30000)), VariantClear(&to);

    // Another size.
    RECT larger = {0, 0, 430, 340};
    CHECK(IOleInPlaceObject_SetObjectRects(place, &larger, &larger) == S_OK && GetWindowRect(child, &at) && at.right - at.left == 430 && at.bottom - at.top == 340);
    LONG width = 0;
    CHECK(IWebBrowser2_get_Width(browser, &width) == S_OK && width == 430);
    if (argc > 1) wait_for(&never, 1, 4000);

    // The end: the control holds the site and the events no more.
    CHECK(IConnectionPoint_Unadvise(point, cookie) == S_OK && IConnectionPoint_Unadvise(point, cookie) == CONNECT_E_NOCONNECTION);
    CHECK(IOleObject_Close(object, OLECLOSE_NOSAVE) == S_OK && deactivated == 1 && !IsWindow(child));
    CHECK(IObjectWithSite_SetSite(sited, NULL) == S_OK && IOleObject_SetClientSite(object, NULL) == S_OK && held == 1);
    if (held != 1) printf("held %ld\n", held);
    custom->table->let(custom), IHTMLDocument2_Release(html), IDispatch_Release(document), IConnectionPoint_Release(point), IConnectionPointContainer_Release(points);
    IObjectWithSite_Release(sited), IViewObject2_Release(view), IOleInPlaceActiveObject_Release(active), IOleInPlaceObject_Release(place), IPersistStreamInit_Release(persist);
    IUnknown_Release(one), IUnknown_Release(two), IOleObject_Release(object), IWebBrowser2_Release(browser);
    CHECK(IOleControl_Release(control) == 0);

    // Windows that go with their parent, and a control that is let go of while its page is on its way.
    for (int i = 0; i < 3; i++) {
        CHECK(CoCreateInstance(&CLSID_WebBrowser, NULL, CLSCTX_INPROC_SERVER, &IID_IWebBrowser2, (void **)&browser) == S_OK);
        CHECK(IWebBrowser2_QueryInterface(browser, &IID_IOleObject, (void **)&object) == S_OK && IOleObject_SetClientSite(object, &site) == S_OK);
        CHECK(IOleObject_DoVerb(object, OLEIVERB_SHOW, NULL, &site, 0, window, &area) == S_OK && go(browser, page) == S_OK);
        if (i == 1) wait_for(&never, 1, 200);
        if (i == 2) DestroyWindow(window), wait_for(&never, 1, 200);
        IOleObject_Release(object), IWebBrowser2_Release(browser);
        CHECK(held == 1);
    }
    wait_for(&never, 1, 300);
    OleUninitialize();
    DeleteFileW(page);
    printf("%d failed\n", failed);
    return failed;
}
