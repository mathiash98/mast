// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/ole/objects.cpp: ole32.dll and combase.dll: apartments, streams, marshaling, the clipboard, errors and the
// Windows Runtime's strings.
#include "check.h"
#include <roapi.h>
#include <winstring.h>
#include <shlobj.h>

static DWORD WINAPI free_threaded(void *) {
    APTTYPE t; APTTYPEQUALIFIER q;
    IS(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
    IS(CoGetApartmentType(&t, &q), S_OK); IS(t, APTTYPE_MTA);
    ULONG_PTR token = 0; IS(CoGetContextToken(&token), S_OK); CHECK(token);
    CoUninitialize();
    return 0;
}
static void apartments() {
    APTTYPE t; APTTYPEQUALIFIER q;
    IS(CoGetApartmentType(&t, &q), CO_E_NOTINITIALIZED);
    IS(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    IS(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_FALSE);
    IS(CoInitializeEx(NULL, COINIT_MULTITHREADED), RPC_E_CHANGED_MODE);
    IS(CoGetApartmentType(&t, &q), S_OK); IS(t, APTTYPE_MAINSTA); IS(q, APTTYPEQUALIFIER_NONE);
    HANDLE h = CreateThread(NULL, 0, free_threaded, NULL, 0, NULL);
    DWORD i = 9;
    IS(CoWaitForMultipleHandles(0, 5000, 1, &h, &i), S_OK); IS(i, 0);
    CloseHandle(h);
    HANDLE e = CreateEvent(NULL, TRUE, FALSE, NULL);
    IS(CoWaitForMultipleHandles(0, 20, 1, &e, &i), RPC_S_CALLPENDING);
    CloseHandle(e);
    IUnknown *c = NULL; IS(CoGetObjectContext(IID_IUnknown, (void **)&c), S_OK); if (c) c->Release();
    IS(CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE, NULL), S_OK);
    IS(CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE, NULL), RPC_E_TOO_LATE);
    CoUninitialize(); CoUninitialize();
    IS(CoGetApartmentType(&t, &q), CO_E_NOTINITIALIZED);
}

static void streams() {
    IStream *s = NULL, *c = NULL; ULONG n = 0; ULARGE_INTEGER at; LARGE_INTEGER to; char b[16] = {};
    IS(CreateStreamOnHGlobal(NULL, TRUE, &s), S_OK);
    IS(s->Write("hello world", 11, &n), S_OK); IS(n, 11);
    to.QuadPart = 6; IS(s->Seek(to, STREAM_SEEK_SET, &at), S_OK); IS(at.QuadPart, 6);
    IS(s->Read(b, 16, &n), S_OK); IS(n, 5); CHECK(!memcmp(b, "world", 5));
    to.QuadPart = -100; IS(s->Seek(to, STREAM_SEEK_CUR, NULL), STG_E_INVALIDFUNCTION);
    HGLOBAL g = NULL; IS(GetHGlobalFromStream(s, &g), S_OK); CHECK(g && GlobalSize(g) >= 11);
    STATSTG st; IS(s->Stat(&st, STATFLAG_NONAME), S_OK); IS(st.type, STGTY_STREAM); IS(st.cbSize.QuadPart, 11);
    IS(s->Clone(&c), S_OK);
    to.QuadPart = 0; c->Seek(to, STREAM_SEEK_SET, NULL); IS(c->Read(b, 5, &n), S_OK); CHECK(!memcmp(b, "hello", 5));
    ULARGE_INTEGER size; size.QuadPart = 3; IS(s->SetSize(size), S_OK);
    c->Release(); IS(s->Release(), 0);
}

static DWORD WINAPI unmarshaling(void *stream) {
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IUnknown *p = NULL;
    IS(CoGetInterfaceAndReleaseStream((IStream *)stream, IID_IUnknown, (void **)&p), S_OK); CHECK(p);
    if (p) p->Release();
    CoUninitialize();
    return 0;
}
static void marshaling() {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    static Counted o;
    IStream *s;
    IS(CoMarshalInterThreadInterfaceInStream(IID_IUnknown, &o, &s), S_OK); CHECK(o.count > 1);
    HANDLE h = CreateThread(NULL, 0, unmarshaling, s, 0, NULL);
    DWORD i; CoWaitForMultipleHandles(0, 5000, 1, &h, &i); CloseHandle(h);
    IS(o.count, 1);
    IGlobalInterfaceTable *t = NULL; DWORD cookie = 0; IUnknown *p = NULL;
    IS(CoCreateInstance(CLSID_StdGlobalInterfaceTable, NULL, CLSCTX_INPROC_SERVER, IID_IGlobalInterfaceTable, (void **)&t), S_OK);
    if (t) {
        IS(t->RegisterInterfaceInGlobal(&o, IID_IUnknown, &cookie), S_OK); CHECK(cookie);
        IS(t->GetInterfaceFromGlobal(cookie, IID_IUnknown, (void **)&p), S_OK); if (p) p->Release();
        IS(t->RevokeInterfaceFromGlobal(cookie), S_OK); CHECK(FAILED(t->RevokeInterfaceFromGlobal(cookie)));
        t->Release();
    }
    IUnknown *m = NULL; IMarshal *im = NULL;
    IS(CoCreateFreeThreadedMarshaler(&o, &m), S_OK); CHECK(m);
    if (m) {
        IS(m->QueryInterface(IID_IMarshal, (void **)&im), S_OK); IS(o.count, 2);
        CLSID c; IS(im->GetUnmarshalClass(IID_IUnknown, &o, MSHCTX_INPROC, NULL, MSHLFLAGS_NORMAL, &c), S_OK); IS(c.Data1, 0x33A);
        im->Release(); IS(m->Release(), 0);
    }
    IS(o.count, 1);
    IS(CoLockObjectExternal(&o, TRUE, FALSE), S_OK); CHECK(o.count > 1); IS(CoLockObjectExternal(&o, FALSE, TRUE), S_OK); IS(o.count, 1);
    ULONG k = CoAddRefServerProcess(); IS(CoReleaseServerProcess(), k - 1);
    CoUninitialize();
}

// An object that another thread takes out of the table while it is asked for: it goes when the question is answered.
struct Slow : Counted {
    HANDLE asked = CreateEventW(NULL, TRUE, FALSE, NULL), revoked = CreateEventW(NULL, TRUE, FALSE, NULL); LONG within = 0; bool slow = false, gone_early = false;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **to) override {
        if (!slow) return Counted::QueryInterface(iid, to);
        within = 1; SetEvent(asked); WaitForSingleObject(revoked, 5000); Sleep(50);
        HRESULT r = Counted::QueryInterface(iid, to); within = 0; return r;
    }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = Counted::Release(); if (!n && within) gone_early = true; return n; }
};
struct Asking { IGlobalInterfaceTable *t; DWORD cookie; IUnknown *p; HRESULT r; };
static DWORD WINAPI ask(void *v) { Asking *a = (Asking *)v; CoInitializeEx(NULL, COINIT_MULTITHREADED); a->r = a->t->GetInterfaceFromGlobal(a->cookie, IID_IUnknown, (void **)&a->p); CoUninitialize(); return 0; }
static DWORD WINAPI leave_out(void *) { CoInitializeEx(NULL, COINIT_MULTITHREADED); return 0; }
static void threads() {
    // A thread that ends without CoUninitialize takes its apartment along.
    APTTYPE type; APTTYPEQUALIFIER more; HANDLE h = CreateThread(NULL, 0, leave_out, NULL, 0, NULL); WaitForSingleObject(h, 5000); CloseHandle(h); IS(CoGetApartmentType(&type, &more), CO_E_NOTINITIALIZED);
    CoInitializeEx(NULL, COINIT_MULTITHREADED); Slow *o = new Slow; Asking a = {}; IS(CoCreateInstance(CLSID_StdGlobalInterfaceTable, NULL, CLSCTX_INPROC_SERVER, IID_IGlobalInterfaceTable, (void **)&a.t), S_OK); if (!a.t) return;
    IS(a.t->RegisterInterfaceInGlobal(o, IID_IUnknown, &a.cookie), S_OK); o->Release(); o->slow = true;
    h = CreateThread(NULL, 0, ask, &a, 0, NULL); IS(WaitForSingleObject(o->asked, 5000), 0); IS(a.t->RevokeInterfaceFromGlobal(a.cookie), S_OK); SetEvent(o->revoked); IS(WaitForSingleObject(h, 5000), 0); CloseHandle(h);
    IS(a.r, S_OK); CHECK(!o->gone_early); IS(o->count, 1); if (a.p) a.p->Release(); IS(o->count, 0); a.t->Release(); CoUninitialize();
}

// Classes that manifests name: this program is their DLL.
static int class_asked;
extern "C" __declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID, REFIID, void **to) { class_asked++; *to = NULL; return CLASS_E_CLASSNOTAVAILABLE; }
static void write_text(const std::wstring &path, const std::string &t) { HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD n; WriteFile(h, t.data(), (DWORD)t.size(), &n, NULL); CloseHandle(h); }
static void manifests() {
    CoInitialize(NULL); wchar_t me[MAX_PATH]; GetModuleFileNameW(NULL, me, MAX_PATH); std::wstring folder(me); folder.resize(folder.rfind(L'\\') + 1);
    const std::string head = "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">";
    write_text(folder + L"classes.manifest", head + "<assemblyIdentity type=\"win32\" name=\"Mast.Test\" version=\"1.0.0.0\"/><file name=\"objects.exe\"><comClass clsid=\"{7D5F1A00-0001-4A11-9C11-4D6173740001}\" threadingModel=\"Both\" progid=\"Mast.Own\"/></file>"
        "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Mast.Parts\" version=\"1.0.0.0\"/></dependentAssembly></dependency></assembly>");
    write_text(folder + L"Mast.Parts.manifest", head + "<assemblyIdentity type=\"win32\" name=\"Mast.Parts\" version=\"1.0.0.0\"/><file name=\"objects.exe\"><comClass clsid=\"{7D5F1A00-0002-4A11-9C11-4D6173740001}\" progid=\"Mast.Part\"/></file></assembly>");
    CLSID own = {0x7D5F1A00, 1, 0x4A11, {0x9C, 0x11, 0x4D, 0x61, 0x73, 0x74, 0, 1}}, part = own, c; part.Data2 = 2; void *p; IS(CLSIDFromProgID(L"Mast.Own", &c), CO_E_CLASSSTRING);
    std::wstring source = folder + L"classes.manifest"; ACTCTXW x = { sizeof x }; x.lpSource = source.c_str(); HANDLE h = CreateActCtxW(&x); CHECK(h != INVALID_HANDLE_VALUE); ULONG_PTR cookie = 0; CHECK(ActivateActCtx(h, &cookie));
    IS(CLSIDFromProgID(L"Mast.Own", &c), S_OK); CHECK(c == own); IS(CLSIDFromProgID(L"mast.part", &c), S_OK); CHECK(c == part); LPOLESTR t = NULL; IS(ProgIDFromCLSID(part, &t), S_OK); TEXT_IS(t, L"Mast.Part"); CoTaskMemFree(t);
    IS(CoGetClassObject(own, CLSCTX_INPROC_SERVER, NULL, IID_IUnknown, &p), CLASS_E_CLASSNOTAVAILABLE); IS(CoGetClassObject(part, CLSCTX_INPROC_SERVER, NULL, IID_IUnknown, &p), CLASS_E_CLASSNOTAVAILABLE); IS(class_asked, 2);
    ACTCTX_SECTION_KEYED_DATA d = { sizeof d }; CHECK(FindActCtxSectionGuid(0, NULL, ACTIVATION_CONTEXT_SECTION_COM_SERVER_REDIRECTION, &part, &d)); IS(d.ulAssemblyRosterIndex, 2);
    CHECK(DeactivateActCtx(0, cookie)); ReleaseActCtx(h); IS(CoGetClassObject(own, CLSCTX_INPROC_SERVER, NULL, IID_IUnknown, &p), REGDB_E_CLASSNOTREG); CoUninitialize();
}

static void clipboard() {
    IS(OleInitialize(NULL), S_OK);
    IDataObject *d = NULL, *g = NULL;
    HWND w = CreateWindowA("STATIC", "", 0, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    CHECK(OpenClipboard(w)); EmptyClipboard();
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, 12); memcpy(GlobalLock(h), L"Ole!\0", 12); GlobalUnlock(h);
    CHECK(SetClipboardData(CF_UNICODETEXT, h)); CloseClipboard();
    IS(OleGetClipboard(&g), S_OK);
    if (g) {
        FORMATETC f = { CF_UNICODETEXT, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL }; STGMEDIUM m = {};
        IS(g->QueryGetData(&f), S_OK); IS(g->GetData(&f, &m), S_OK);
        if (m.hGlobal) { TEXT_IS((wchar_t *)GlobalLock(m.hGlobal), L"Ole!"); GlobalUnlock(m.hGlobal); }
        ReleaseStgMedium(&m);
        f.cfFormat = CF_WAVE; CHECK(FAILED(g->QueryGetData(&f)));
        IS(OleIsCurrentClipboard(g), S_FALSE);
        g->Release();
    }
    IS(OleSetClipboard(NULL), S_OK); (void)d;
    DestroyWindow(w);
    OleUninitialize();
}

static void errors() {
    ICreateErrorInfo *c = NULL; IErrorInfo *e = NULL, *f = NULL; BSTR b = NULL;
    IS(GetErrorInfo(0, &e), S_FALSE);
    IS(CreateErrorInfo(&c), S_OK); wchar_t t[] = L"It broke"; IS(c->SetDescription(t), S_OK);
    IS(c->QueryInterface(IID_IErrorInfo, (void **)&e), S_OK); IS(SetErrorInfo(0, e), S_OK); e->Release(); c->Release();
    IS(GetErrorInfo(0, &f), S_OK); if (f) { f->GetDescription(&b); TEXT_IS(b, L"It broke"); SysFreeString(b); IS(f->Release(), 0); }
    IS(GetErrorInfo(0, &f), S_FALSE);
}

static void strings() {
    HSTRING a = NULL, b = NULL, c = NULL, r; HSTRING_HEADER h; UINT32 n; INT32 o; BOOL z;
    IS(WindowsCreateString(L"Windows", 7, &a), S_OK); IS(WindowsCreateStringReference(L".Foundation", 11, &h, &r), S_OK);
    IS(WindowsConcatString(a, r, &b), S_OK); TEXT_IS(WindowsGetStringRawBuffer(b, &n), L"Windows.Foundation"); IS(n, 18);
    IS(WindowsDuplicateString(r, &c), S_OK); IS(WindowsCompareStringOrdinal(c, r, &o), S_OK); IS(o, 0); IS(WindowsDeleteString(c), S_OK);
    IS(WindowsSubstringWithSpecifiedLength(b, 8, 5, &c), S_OK); TEXT_IS(WindowsGetStringRawBuffer(c, NULL), L"Found"); WindowsDeleteString(c);
    IS(WindowsCreateString(NULL, 0, &c), S_OK); CHECK(!c); CHECK(WindowsIsStringEmpty(c)); TEXT_IS(WindowsGetStringRawBuffer(c, &n), L"");
    IS(WindowsCreateString(L"a\0b", 3, &c), S_OK); IS(WindowsStringHasEmbeddedNull(c, &z), S_OK); CHECK(z); WindowsDeleteString(c);
    WindowsDeleteString(a); WindowsDeleteString(b);
    IS(RoInitialize(RO_INIT_MULTITHREADED), S_OK);
    void *f = NULL; WindowsCreateString(L"No.Such.Class", 13, &a); IS(RoGetActivationFactory(a, IID_IUnknown, &f), REGDB_E_CLASSNOTREG); WindowsDeleteString(a);
    RoUninitialize();
}
static const Test tests[] = { { "apartments", apartments }, { "streams", streams }, { "marshaling", marshaling }, { "threads", threads }, { "manifests", manifests }, { "clipboard", clipboard }, { "errors", errors }, { "strings", strings } };
MAIN(tests)
