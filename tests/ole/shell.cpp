// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/ole/shell.cpp: the shell's objects: known folders, items with their properties and pictures, file operations with a sink, and the
// small ones that programs make in passing.
#include "check.h"
#include <shobjidl.h>
#include <shlobj.h>
#include <shlguid.h>
#include <propkey.h>

template <class T> struct P {
    T *p = NULL;
    ~P() { if (p) p->Release(); }
    T *operator->() const { return p; }
    operator T *() const { return p; }
    T **to() { if (p) p->Release(); p = NULL; return &p; }
    void **any() { return (void **)to(); }
};
template <class T> static HRESULT make(REFCLSID c, P<T> &to) { return CoCreateInstance(c, NULL, CLSCTX_INPROC_SERVER, __uuidof(T), to.any()); }
static std::wstring taken(LPWSTR w) { std::wstring s(w ? w : L"(none)"); CoTaskMemFree(w); return s; }
#define NAMED(x, v) do { std::wstring s_ = (x); if (_wcsicmp(s_.c_str(), v)) { printf("  line %d: %s is \"%ls\", not \"%ls\"\n", __LINE__, #x, s_.c_str(), std::wstring(v).c_str()); failures++; } } while (0)

static const wchar_t *ROOT = L"C:\\Test shell";
static std::wstring at(const std::wstring &name) { return std::wstring(ROOT) + L"\\" + name; }
static void put(const std::wstring &path, const char *text) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD n;
    CHECK(h != INVALID_HANDLE_VALUE); WriteFile(h, text, (DWORD)strlen(text), &n, NULL); CloseHandle(h);
}
static std::string got(const std::wstring &path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); if (h == INVALID_HANDLE_VALUE) return "(none)";
    char b[64]; DWORD n = 0; ReadFile(h, b, sizeof b, &n, NULL); CloseHandle(h); return std::string(b, n);
}
static bool there(const std::wstring &path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }
static HRESULT item(const std::wstring &path, P<IShellItem> &to) { return SHCreateItemFromParsingName(path.c_str(), NULL, IID_IShellItem, to.any()); }
static std::wstring path_of(IShellItem *i) { LPWSTR w = NULL; return !i || FAILED(i->GetDisplayName(SIGDN_FILESYSPATH, &w)) ? L"(none)" : taken(w); }

static void test_folders() {
    P<IKnownFolderManager> m; OK(make(CLSID_KnownFolderManager, m)); if (!m) return;
    KNOWNFOLDERID *ids = NULL; UINT n = 0; OK(m->GetFolderIds(&ids, &n)); CHECK(n > 70);
    for (UINT i = 0; i < n; i++) {
        P<IKnownFolder> f; OK(m->GetFolder(ids[i], f.to())); if (!f) continue;
        KNOWNFOLDERID id; OK(f->GetId(&id)); CHECK(id == ids[i]);
        LPWSTR a = NULL, b = NULL; OK(f->GetPath(0, &a)); OK(SHGetKnownFolderPath(ids[i], 0, NULL, &b)); NAMED(taken(a), taken(b).c_str());
        KF_CATEGORY c = (KF_CATEGORY)0; OK(f->GetCategory(&c)); CHECK(c >= KF_CATEGORY_FIXED && c <= KF_CATEGORY_PERUSER);
    }
    CoTaskMemFree(ids);
    P<IKnownFolder> f; OK(m->GetFolder(FOLDERID_Documents, f.to()));
    KNOWNFOLDER_DEFINITION d; memset(&d, 0xCC, sizeof d); OK(f->GetFolderDefinition(&d));
    IS(d.category, KF_CATEGORY_PERUSER); NAMED(d.pszName, L"Personal"); CHECK(d.fidParent == FOLDERID_Profile); NAMED(d.pszRelativePath, L"Documents");
    CHECK(!d.pszDescription && !d.pszIcon && !d.pszSecurity); IS(d.dwAttributes, (DWORD)-1); IS(d.kfdFlags, 0); CHECK(d.ftidType != GUID_NULL);
    FreeKnownFolderDefinitionFields(&d);
    P<IShellItem> i; OK(f->GetShellItem(0, IID_IShellItem, i.any())); NAMED(path_of(i), L"C:\\Users\\User\\Documents");
    PIDLIST_ABSOLUTE list = NULL; OK(f->GetIDList(0, &list)); P<IKnownFolder> g; OK(m->FindFolderFromIDList(list, g.to())); ILFree(list);
    KNOWNFOLDERID id; OK(g->GetId(&id)); CHECK(id == FOLDERID_Documents);
    int csidl = 0; OK(m->FolderIdToCsidl(FOLDERID_Documents, &csidl)); IS(csidl, CSIDL_PERSONAL); IS(m->FolderIdToCsidl(FOLDERID_Downloads, &csidl), E_INVALIDARG);
    OK(m->FolderIdFromCsidl(CSIDL_APPDATA, &id)); CHECK(id == FOLDERID_RoamingAppData);
    OK(m->GetFolderByName(L"local appdata", f.to())); OK(f->GetId(&id)); CHECK(id == FOLDERID_LocalAppData);
    CHECK(FAILED(m->GetFolderByName(L"No such folder", f.to())) && !f);
    CHECK(FAILED(m->FindFolderFromPath(L"C:\\Users\\User\\Documents\\a\\b", FFFP_EXACTMATCH, f.to())));
    OK(m->FindFolderFromPath(L"C:\\Users\\User\\Documents\\a\\b", FFFP_NEARESTPARENTMATCH, f.to())); OK(f->GetId(&id)); CHECK(id == FOLDERID_Documents);
}

static void test_items() {
    CreateDirectoryW(ROOT, NULL); put(at(L"item.txt"), "12345");
    P<IShellItem2> i; OK(SHCreateItemFromParsingName(at(L"item.txt").c_str(), NULL, IID_IShellItem2, i.any())); if (!i) return;
    NAMED(path_of(i), at(L"item.txt").c_str());
    ULONGLONG size = 0; OK(i->GetUInt64(PKEY_Size, &size)); IS(size, 5);
    LPWSTR w = NULL; OK(i->GetString(PKEY_ItemNameDisplay, &w)); NAMED(taken(w), L"item.txt"); w = NULL; OK(i->GetString(PKEY_FileExtension, &w)); NAMED(taken(w), L".txt");
    FILETIME t, u; WIN32_FILE_ATTRIBUTE_DATA a; OK(i->GetFileTime(PKEY_DateModified, &t)); GetFileAttributesExW(at(L"item.txt").c_str(), GetFileExInfoStandard, &a); u = a.ftLastWriteTime; CHECK(!CompareFileTime(&t, &u));
    ULONG bits = 0; OK(i->GetUInt32(PKEY_FileAttributes, &bits)); IS(bits, a.dwFileAttributes);
    PROPVARIANT v; PropVariantInit(&v); OK(i->GetProperty(PKEY_Size, &v)); IS(v.vt, VT_UI8); IS(v.uhVal.QuadPart, 5); PropVariantClear(&v);
    IS(i->GetUInt64(PKEY_Title, &size), HRESULT_FROM_WIN32(ERROR_NOT_FOUND)); CHECK(FAILED(i->GetUInt64(PKEY_ItemNameDisplay, &size)));
    P<IPropertyStore> s; OK(i->GetPropertyStore(GPS_DEFAULT, IID_IPropertyStore, s.any())); OK(s->GetValue(PKEY_FileName, &v)); IS(v.vt, VT_LPWSTR); if (v.vt == VT_LPWSTR) NAMED(v.pwszVal, L"item.txt"); PropVariantClear(&v);
    OK(i->Update(NULL));
    P<IShellItemImageFactory> f; OK(i->QueryInterface(IID_IShellItemImageFactory, f.any()));
    for (int side : { 16, 48, 200 }) {
        HBITMAP h = NULL; SIZE z = { side, side }; OK(f->GetImage(z, SIIGBF_ICONONLY, &h)); BITMAP b = {};
        CHECK(GetObjectW(h, sizeof b, &b)); IS(b.bmWidth, side); IS(b.bmHeight, side); IS(b.bmBitsPixel, 32); DeleteObject(h);
    }
    HBITMAP h = (HBITMAP)1; SIZE z = { 48, 48 }; CHECK(FAILED(f->GetImage(z, SIIGBF_THUMBNAILONLY, &h)) && !h);
    P<IUnknown> x, y; OK(f->QueryInterface(IID_IUnknown, x.any())); OK(i->QueryInterface(IID_IUnknown, y.any())); CHECK(x.p == y.p);
}

// Writes down what it hears, and can say no to one name.
struct Sink : IFileOperationProgressSink {
    LONG count = 1; std::wstring heard, no, last; HRESULT result = S_OK, end = 1;
    HRESULT note(const wchar_t *what, IShellItem *i) { std::wstring p = path_of(i); std::wstring n = p.substr(p.rfind(L'\\') + 1); heard += what; heard += n; heard += L' '; return n == no ? E_ABORT : S_OK; }
    HRESULT after(HRESULT r, IShellItem *i) { result = r; last = i ? path_of(i) : L""; heard += FAILED(r) ? L"- " : L"+ "; return S_OK; }
    STDMETHODIMP QueryInterface(REFIID, void **to) override { *to = this; AddRef(); return S_OK; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++count; }
    STDMETHODIMP_(ULONG) Release() override { return --count; }
    STDMETHODIMP StartOperations() override { heard += L"start "; return S_OK; }
    STDMETHODIMP FinishOperations(HRESULT r) override { heard += L"end"; end = r; return S_OK; }
    STDMETHODIMP PreRenameItem(DWORD, IShellItem *i, LPCWSTR) override { return note(L"rename:", i); }
    STDMETHODIMP PostRenameItem(DWORD, IShellItem *, LPCWSTR, HRESULT r, IShellItem *n) override { return after(r, n); }
    STDMETHODIMP PreMoveItem(DWORD, IShellItem *i, IShellItem *, LPCWSTR) override { return note(L"move:", i); }
    STDMETHODIMP PostMoveItem(DWORD, IShellItem *, IShellItem *, LPCWSTR, HRESULT r, IShellItem *n) override { return after(r, n); }
    STDMETHODIMP PreCopyItem(DWORD, IShellItem *i, IShellItem *, LPCWSTR) override { return note(L"copy:", i); }
    STDMETHODIMP PostCopyItem(DWORD, IShellItem *, IShellItem *, LPCWSTR, HRESULT r, IShellItem *n) override { return after(r, n); }
    STDMETHODIMP PreDeleteItem(DWORD, IShellItem *i) override { return note(L"delete:", i); }
    STDMETHODIMP PostDeleteItem(DWORD, IShellItem *, HRESULT r, IShellItem *n) override { return after(r, n); }
    STDMETHODIMP PreNewItem(DWORD, IShellItem *i, LPCWSTR) override { return note(L"new:", i); }
    STDMETHODIMP PostNewItem(DWORD, IShellItem *, LPCWSTR, LPCWSTR, DWORD, HRESULT r, IShellItem *n) override { return after(r, n); }
    STDMETHODIMP UpdateProgress(UINT all, UINT done) override { CHECK(done <= all); return S_OK; }
    STDMETHODIMP ResetTimer() override { return S_OK; }
    STDMETHODIMP PauseTimer() override { return S_OK; }
    STDMETHODIMP ResumeTimer() override { return S_OK; }
};

static void test_operations() {
    CreateDirectoryW(ROOT, NULL); CreateDirectoryW(at(L"to").c_str(), NULL); CreateDirectoryW(at(L"tree").c_str(), NULL);
    put(at(L"a.txt"), "a"); put(at(L"b.txt"), "b"); put(at(L"c.txt"), "c"); put(at(L"tree\\d.txt"), "d");
    P<IShellItem> a, b, c, tree, to; OK(item(at(L"a.txt"), a)); OK(item(at(L"b.txt"), b)); OK(item(at(L"c.txt"), c)); OK(item(at(L"tree"), tree)); OK(item(at(L"to"), to));
    P<IFileOperation> o; OK(make(CLSID_FileOperation, o)); if (!o) return;
    Sink sink, own; DWORD cookie = 0; OK(o->Advise(&sink, &cookie)); OK(o->SetOperationFlags(FOF_NO_UI));
    // Written down, and done at the end.
    OK(o->CopyItem(a, to, L"copy.txt", NULL)); OK(o->MoveItem(b, to, NULL, NULL)); OK(o->RenameItem(c, L"C2.txt", &own)); OK(o->CopyItem(tree, to, NULL, NULL));
    OK(o->NewItem(to, FILE_ATTRIBUTE_DIRECTORY, L"folder", NULL, NULL)); OK(o->NewItem(to, FILE_ATTRIBUTE_NORMAL, L"file.txt", NULL, NULL));
    CHECK(!there(at(L"to\\copy.txt")) && there(at(L"b.txt")));
    OK(o->PerformOperations()); BOOL aborted = TRUE; OK(o->GetAnyOperationsAborted(&aborted)); CHECK(!aborted);
    CHECK(got(at(L"to\\copy.txt")) == "a" && got(at(L"a.txt")) == "a" && got(at(L"to\\b.txt")) == "b" && !there(at(L"b.txt")) && got(at(L"C2.txt")) == "c" && !there(at(L"c.txt")));
    CHECK(got(at(L"to\\tree\\d.txt")) == "d" && got(at(L"to\\file.txt")).empty() && GetFileAttributesW(at(L"to\\folder").c_str()) & FILE_ATTRIBUTE_DIRECTORY);
    NAMED(sink.heard, L"start copy:a.txt + move:b.txt + rename:c.txt + copy:tree + new:to + new:to + end"); IS(sink.end, S_OK); NAMED(sink.last, at(L"to\\file.txt").c_str());
    NAMED(own.heard, L"rename:c.txt + "); NAMED(own.last, at(L"C2.txt").c_str()); IS(own.count, 1);
    // Nothing is done twice.
    sink.heard.clear(); OK(o->PerformOperations()); NAMED(sink.heard, L"start end");
    // Another name if its own is taken.
    OK(o->SetOperationFlags(FOF_NO_UI | FOF_RENAMEONCOLLISION)); OK(o->CopyItem(a, to, L"copy.txt", NULL)); OK(o->PerformOperations());
    NAMED(sink.last, at(L"to\\copy (2).txt").c_str()); CHECK(got(sink.last) == "a");
    // The newer one stays.
    put(at(L"to\\new.txt"), "new"); FILETIME old = { 0, 0x01A00000 }; HANDLE h = CreateFileW(at(L"a.txt").c_str(), GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL); SetFileTime(h, NULL, NULL, &old); CloseHandle(h);
    OK(o->SetOperationFlags(FOF_NO_UI | FOFX_KEEPNEWERFILE)); OK(o->CopyItem(a, to, L"new.txt", NULL)); OK(o->PerformOperations()); CHECK(got(at(L"to\\new.txt")) == "new");
    // One that fails is left out, and the rest is done; or it is the end.
    P<IShellItem> gone; put(at(L"gone.txt"), "x"); OK(item(at(L"gone.txt"), gone)); DeleteFileW(at(L"gone.txt").c_str());
    OK(o->SetOperationFlags(FOF_NO_UI)); OK(o->CopyItem(gone, to, NULL, NULL)); OK(o->CopyItem(a, to, L"1.txt", NULL)); OK(o->PerformOperations());
    OK(o->GetAnyOperationsAborted(&aborted)); CHECK(aborted && there(at(L"to\\1.txt")));
    OK(o->SetOperationFlags(FOF_NO_UI | FOFX_EARLYFAILURE)); OK(o->CopyItem(gone, to, NULL, NULL)); OK(o->CopyItem(a, to, L"2.txt", NULL)); IS(o->PerformOperations(), HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)); CHECK(!there(at(L"to\\2.txt")));
    // The program's own no ends it all.
    sink.no = L"C2.txt"; P<IShellItem> c2; OK(item(at(L"C2.txt"), c2)); OK(o->SetOperationFlags(FOF_NO_UI)); OK(o->DeleteItem(c2, NULL)); OK(o->CopyItem(a, to, L"3.txt", NULL));
    CHECK(FAILED(o->PerformOperations())); CHECK(there(at(L"C2.txt")) && !there(at(L"to\\3.txt"))); OK(o->GetAnyOperationsAborted(&aborted)); CHECK(aborted); sink.no.clear();
    // Many at once, and gone for good.
    P<IShellItem> in; OK(item(at(L"to\\tree"), in)); P<IShellItemArray> all; OK(SHCreateShellItemArrayFromShellItem(in, IID_IShellItemArray, all.any())); OK(o->DeleteItems(all)); OK(o->PerformOperations()); CHECK(!there(at(L"to\\tree")));
    P<IEnumShellItems> each; OK(to->BindToHandler(NULL, BHID_EnumItems, IID_IEnumShellItems, each.any())); P<IShellItem> tree2; OK(item(at(L"tree"), tree2));
    OK(o->MoveItems(each, tree2)); OK(o->PerformOperations()); CHECK(there(at(L"tree\\1.txt")) && !there(at(L"to\\1.txt")) && there(at(L"tree\\folder")));
    // Into itself, and names that aren't.
    OK(o->SetOperationFlags(FOF_NO_UI | FOFX_EARLYFAILURE)); OK(o->CopyItem(tree2, tree2, NULL, NULL)); CHECK(FAILED(o->PerformOperations())); IS(o->RenameItem(a, L"x\\y", NULL), E_INVALIDARG); IS(o->CopyItem(NULL, to, NULL, NULL), E_INVALIDARG);
    OK(o->Unadvise(cookie)); IS(sink.count, 1); CHECK(FAILED(o->Unadvise(cookie)));
    // What was written down and not done lets go of what it has.
    P<IShellItem> last; OK(item(at(L"a.txt"), last)); OK(o->DeleteItem(last, NULL)); o.p->Release(); o.p = NULL; CHECK(there(at(L"a.txt"))); IS((last.p->AddRef(), last.p->Release()), 1);
}

static void test_lists() {
    P<IObjectCollection> l; OK(make(CLSID_EnumerableObjectCollection, l)); if (!l) return;
    P<IShellLinkW> k; OK(make(CLSID_ShellLink, k)); P<IMalloc> m; OK(SHGetMalloc(m.to()));
    OK(l->AddObject(k)); OK(l->AddObject(m)); UINT n = 0; OK(l->GetCount(&n)); IS(n, 2);
    P<IObjectCollection> two; OK(make(CLSID_EnumerableObjectCollection, two)); P<IObjectArray> a; OK(l->QueryInterface(IID_IObjectArray, a.any())); OK(two->AddFromArray(a)); OK(two->AddFromArray(a)); OK(two->GetCount(&n)); IS(n, 4);
    OK(two->RemoveObjectAt(0)); P<IMalloc> back; OK(two->GetAt(0, IID_IMalloc, back.any())); CHECK(back.p == m.p); CHECK(FAILED(two->GetAt(3, IID_IMalloc, back.any())) && !back); OK(two->Clear()); OK(two->GetCount(&n)); IS(n, 0);
    P<ICustomDestinationList> d; OK(make(CLSID_DestinationList, d)); OK(d->SetAppID(L"Mast.Test")); P<IObjectArray> r; UINT slots = 0;
    OK(d->BeginList(&slots, IID_IObjectArray, r.any())); CHECK(slots); OK(r->GetCount(&n)); IS(n, 0); OK(d->AddUserTasks(a)); OK(d->AppendCategory(L"Games", a)); OK(d->AppendKnownCategory(KDC_RECENT)); OK(d->CommitList()); OK(d->DeleteList(NULL));
}

static void test_small() {
    P<IDropTargetHelper> t; OK(make(CLSID_DragDropHelper, t)); if (!t) return;
    POINT at0 = { 1, 2 }; OK(t->DragEnter(NULL, NULL, &at0, 1)); OK(t->DragOver(&at0, 1)); OK(t->DragLeave()); OK(t->Show(TRUE));
    P<IDragSourceHelper> h; OK(t->QueryInterface(IID_IDragSourceHelper, h.any())); P<IDataObject> data; OK(SHCreateDataObject(NULL, 0, NULL, NULL, IID_IDataObject, data.any()));
    SHDRAGIMAGE g = {}; g.sizeDragImage = { 4, 4 }; g.hbmpDragImage = CreateBitmap(4, 4, 1, 32, NULL); OK(h->InitializeFromBitmap(&g, data)); BITMAP b; CHECK(!GetObjectW(g.hbmpDragImage, sizeof b, &b));
    P<IProgressDialog> p; OK(CoCreateInstance(CLSID_ProgressDialog, NULL, CLSCTX_INPROC_SERVER, IID_IProgressDialog, p.any())); OK(p->SetTitle(L"Title")); OK(p->StartProgressDialog(NULL, NULL, PROGDLG_NORMAL, NULL)); OK(p->SetLine(1, L"One", FALSE, NULL)); OK(p->SetProgress(1, 2)); OK(p->SetProgress64(1, 2)); CHECK(!p->HasUserCancelled()); OK(p->StopProgressDialog());
    HKEY k; RegCreateKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.masttest", &k); RegSetValueW(k, NULL, REG_SZ, L"Mast.Test.1", 0); RegCloseKey(k); RegCreateKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\Mast.Test.1", &k); RegCloseKey(k);
    RegCreateKeyW(HKEY_CURRENT_USER, L"Software\\MastTest\\Capabilities\\FileAssociations", &k); RegSetValueExW(k, L".masttest", 0, REG_SZ, (BYTE *)L"Mast.Test.1", 24); RegCloseKey(k);
    RegCreateKeyW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", &k); RegSetValueExW(k, L"Mast Test", 0, REG_SZ, (BYTE *)L"Software\\MastTest\\Capabilities", 62); RegCloseKey(k);
    P<IApplicationAssociationRegistration> r; OK(make(CLSID_ApplicationAssociationRegistration, r)); LPWSTR w = NULL; OK(r->QueryCurrentDefault(L".masttest", AT_FILEEXTENSION, AL_EFFECTIVE, &w)); NAMED(taken(w), L"Mast.Test.1");
    BOOL is = FALSE; OK(r->QueryAppIsDefault(L".masttest", AT_FILEEXTENSION, AL_EFFECTIVE, L"Mast Test", &is)); CHECK(is); CHECK(FAILED(r->QueryCurrentDefault(L".nobody", AT_FILEEXTENSION, AL_EFFECTIVE, &w)) && !w);
    // By their class objects too.
    P<IClassFactory> f; if (SUCCEEDED(CoGetClassObject(CLSID_FileOperation, CLSCTX_INPROC_SERVER, NULL, IID_IClassFactory, f.any()))) { P<IFileOperation> o; OK(f->CreateInstance(NULL, IID_IFileOperation, o.any())); }
    P<IUnknown> none; IS(CoCreateInstance(CLSID_FileOperation, NULL, CLSCTX_INPROC_SERVER, IID_IStream, none.any()), E_NOINTERFACE); CHECK(!none);
}

// A DLL with icons of its own: one of the system's, copied, with three groups, 5, 7 and 1000, of 16 and 48 pixels in one colour each.
static std::vector<BYTE> square(int side, COLORREF c) {
    std::vector<BYTE> b(sizeof(BITMAPINFOHEADER) + side * side * 4 + (side + 31) / 32 * 4 * side); BITMAPINFOHEADER h = { sizeof h, side, 2 * side, 1, 32 }; memcpy(b.data(), &h, sizeof h);
    for (int i = 0; i < side * side; i++) { DWORD v = 0xFF000000 | c; memcpy(&b[sizeof h + 4 * i], &v, 4); }
    return b;
}
static void put_group(HANDLE u, WORD group, WORD first, COLORREF c) {
    int sides[] = { 16, 48 }; std::vector<BYTE> dir = { 0, 0, 1, 0, 2, 0 };
    for (int i = 0; i < 2; i++) {
        std::vector<BYTE> b = square(sides[i], c + i); WORD id = first + i; DWORD n = b.size(); CHECK(UpdateResourceW(u, MAKEINTRESOURCEW(3), MAKEINTRESOURCEW(id), 0, b.data(), n));
        BYTE e[14] = { (BYTE)sides[i], (BYTE)sides[i], 0, 0, 1, 0, 32, 0 }; memcpy(e + 8, &n, 4); memcpy(e + 12, &id, 2); dir.insert(dir.end(), e, e + 14);
    }
    CHECK(UpdateResourceW(u, MAKEINTRESOURCEW(14), MAKEINTRESOURCEW(group), 0, dir.data(), dir.size()));
}
// What an icon looks like: its side, and the colour in the middle.
static void looks(int line, HICON h, int side, COLORREF c) {
    ICONINFO ii = {}; BITMAP b = {}; bool ok = h && GetIconInfo(h, &ii) && GetObjectW(ii.hbmColor, sizeof b, &b); DWORD v = 0;
    if (ok) { HDC dc = CreateCompatibleDC(NULL); BITMAPINFO bi = {}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), b.bmWidth, -b.bmHeight, 1, 32 }; std::vector<DWORD> p(b.bmWidth * b.bmHeight); GetDIBits(dc, ii.hbmColor, 0, b.bmHeight, p.data(), &bi, 0); v = p[p.size() / 2 + b.bmWidth / 2] & 0xFFFFFF; DeleteDC(dc); }
    if (!ok || b.bmWidth != side || b.bmHeight != side || v != c) { printf("  line %d: %ldx%ld of %lx, not %d of %lx\n", line, b.bmWidth, b.bmHeight, v, side, c); failures++; }
    DeleteObject(ii.hbmColor); DeleteObject(ii.hbmMask); DestroyIcon(h);
}
#define LOOKS(h, side, c) looks(__LINE__, h, side, c)
static void test_icons() {
    CreateDirectoryW(ROOT, NULL); wchar_t self[MAX_PATH]; std::wstring exe = at(L"icons.dll"), ico = at(L"one.ico"); CHECK(CopyFileW(L"C:\\Windows\\System32\\version.dll", exe.c_str(), FALSE));
    HANDLE u = BeginUpdateResourceW(exe.c_str(), FALSE); put_group(u, 5, 1, 0x100000); put_group(u, 7, 3, 0x200000); put_group(u, 1000, 5, 0x300000); CHECK(EndUpdateResourceW(u, FALSE));
    IS(ExtractIconExW(exe.c_str(), -1, NULL, NULL, 0), 3); IS((INT_PTR)ExtractIconW(NULL, exe.c_str(), (UINT)-1), 3);
    HICON l[5] = {}, s[5] = {}; memset(l, 0xCC, sizeof l); IS(ExtractIconExW(exe.c_str(), 0, l, s, 5), 3);
    for (int i = 0; i < 3; i++) { LOOKS(l[i], 32, 0x100000 * (i + 1) + 1); LOOKS(s[i], 16, 0x100000 * (i + 1)); }
    IS(ExtractIconExW(exe.c_str(), 2, l, NULL, 1), 1); LOOKS(l[0], 32, 0x300001); IS(ExtractIconExW(exe.c_str(), 3, l, NULL, 1), 0);
    IS(ExtractIconExW(exe.c_str(), -7, l, s, 1), 1); LOOKS(l[0], 32, 0x200001); LOOKS(s[0], 16, 0x200000); IS(ExtractIconExW(exe.c_str(), -8, l, s, 1), 0);
    LOOKS(ExtractIconW(NULL, exe.c_str(), 1), 32, 0x200001); LOOKS(ExtractIconW(NULL, exe.c_str(), (UINT)-1000), 32, 0x300001); CHECK(!ExtractIconW(NULL, exe.c_str(), 9));
    UINT ids[4] = {}; IS(PrivateExtractIconsW(exe.c_str(), 1, 48, 48, l, ids, 1, 0), 1); LOOKS(l[0], 48, 0x200001); IS(ids[0], 4);
    IS(PrivateExtractIconsW(exe.c_str(), 0, MAKELONG(48, 16), MAKELONG(48, 16), l, ids, 2, 0), 2); LOOKS(l[0], 48, 0x100001); LOOKS(l[1], 16, 0x100000);
    IS(PrivateExtractIconsW(exe.c_str(), 0, 128, 128, NULL, NULL, 0, 0), 3); IS(PrivateExtractIconsW(exe.c_str(), 0, 128, 128, l, NULL, 1, 0), 1); LOOKS(l[0], 128, 0x100001);
    OK(SHDefExtractIconW(exe.c_str(), 2, 0, &l[0], &s[0], MAKELONG(48, 16))); LOOKS(l[0], 48, 0x300001); LOOKS(s[0], 16, 0x300000); IS(SHDefExtractIconW(exe.c_str(), 3, 0, &l[0], NULL, 0), S_FALSE);
    // Files of icons, others, and none.
    std::vector<BYTE> b = square(16, 0x445566); DWORD n = b.size(), from = 22; BYTE head[22] = { 0, 0, 1, 0, 1, 0, 16, 16, 0, 0, 1, 0, 32, 0 }; memcpy(head + 14, &n, 4); memcpy(head + 18, &from, 4);
    HANDLE f = CreateFileW(ico.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); WriteFile(f, head, 22, &n, NULL); WriteFile(f, b.data(), b.size(), &n, NULL); CloseHandle(f);
    IS(ExtractIconExW(ico.c_str(), -1, NULL, NULL, 0), 1); IS(ExtractIconExW(ico.c_str(), 0, l, s, 2), 1); LOOKS(l[0], 32, 0x445566); LOOKS(s[0], 16, 0x445566);
    put(at(L"text.txt"), "text, and no icon"); IS((INT_PTR)ExtractIconW(NULL, at(L"text.txt").c_str(), 0), 1); IS((int)ExtractIconExW(at(L"none.exe").c_str(), 0, l, s, 1), -1); IS(GetLastError(), ERROR_FILE_NOT_FOUND);
    IS((int)PrivateExtractIconsW(at(L"none.exe").c_str(), 0, 32, 32, l, NULL, 1, 0), -1);
    WORD i = 0; HICON a = ExtractAssociatedIconW(NULL, wcscpy(self, at(L"text.txt").c_str()), &i); CHECK(a && a != (HICON)1);
}

// A shortcut's properties and other data, in its file and in a stream.
static void test_links() {
    CreateDirectoryW(ROOT, NULL); std::wstring file = at(L"app.lnk"); const wchar_t *program = L"C:\\Windows\\System32\\cmd.exe";
    P<IShellLinkW> l; OK(make(CLSID_ShellLink, l)); if (!l) return; OK(l->SetPath(program)); OK(l->SetArguments(L"/c exit")); OK(l->SetIconLocation(L"C:\\a.dll", -3));
    P<IPropertyStore> s; OK(l->QueryInterface(IID_IPropertyStore, s.any())); if (!s) return;
    PROPVARIANT v; PropVariantInit(&v); v.vt = VT_LPWSTR; v.pwszVal = (LPWSTR)L"Mast.Test.Program"; OK(s->SetValue(PKEY_AppUserModel_ID, v)); v.pwszVal = (LPWSTR)L"A title"; OK(s->SetValue(PKEY_Title, v));
    PROPVARIANT b; PropVariantInit(&b); b.vt = VT_BOOL; b.boolVal = VARIANT_TRUE; OK(s->SetValue(PKEY_AppUserModel_PreventPinning, b)); OK(s->Commit()); DWORD n = 0; OK(s->GetCount(&n)); IS(n, 3);
    P<IUnknown> x, y; OK(s->QueryInterface(IID_IUnknown, x.any())); OK(l->QueryInterface(IID_IUnknown, y.any())); CHECK(x.p == y.p);
    // Extra data: a block of the program's own, and the flag for "as administrator".
    P<IShellLinkDataList> d; OK(l->QueryInterface(IID_IShellLinkDataList, d.any())); DWORD own[3] = { 12, 0xA0001234, 77 }, flags = 0; OK(d->AddDataBlock(own)); OK(d->GetFlags(&flags)); CHECK(flags & 0x20); OK(d->SetFlags(flags | 0x2000));
    P<IPersistFile> f; OK(l->QueryInterface(IID_IPersistFile, f.any())); IS(f->IsDirty(), S_OK); OK(f->Save(file.c_str(), TRUE)); IS(f->IsDirty(), S_FALSE);
    // The bytes are those of the format: the block's signature, then the size of the first kind and "1SPS", and at the end nothing more.
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); std::vector<BYTE> bytes(GetFileSize(h, NULL)); ReadFile(h, bytes.data(), bytes.size(), &n, NULL); CloseHandle(h);
    DWORD mark = 0xA0000009; size_t found = 0; for (size_t i = 4; i + 16 < bytes.size(); i++) if (!memcmp(&bytes[i], &mark, 4)) found = i;
    CHECK(found); if (found) { DWORD size, first; memcpy(&size, &bytes[found - 4], 4); memcpy(&first, &bytes[found + 4], 4); CHECK(!memcmp(&bytes[found + 8], "1SPS", 4)); CHECK(first >= 28 && first < size); IS(found - 4 + size + 4, bytes.size()); }
    // Another object reads them.
    P<IShellLinkW> m; OK(make(CLSID_ShellLink, m)); P<IPersistFile> g; OK(m->QueryInterface(IID_IPersistFile, g.any())); OK(g->Load(file.c_str(), STGM_READ));
    P<IPropertyStore> r; OK(m->QueryInterface(IID_IPropertyStore, r.any())); OK(r->GetCount(&n)); IS(n, 3); PROPVARIANT w; OK(r->GetValue(PKEY_AppUserModel_ID, &w)); IS(w.vt, VT_LPWSTR); if (w.vt == VT_LPWSTR) NAMED(w.pwszVal, L"Mast.Test.Program"); PropVariantClear(&w);
    OK(r->GetValue(PKEY_AppUserModel_PreventPinning, &w)); IS(w.vt, VT_BOOL); IS(w.boolVal, VARIANT_TRUE); wchar_t t[MAX_PATH]; int i = 0; OK(m->GetIconLocation(t, MAX_PATH, &i)); IS(i, -3); OK(m->GetPath(t, MAX_PATH, NULL, 0)); NAMED(t, program);
    P<IShellLinkDataList> e; OK(m->QueryInterface(IID_IShellLinkDataList, e.any())); OK(e->GetFlags(&flags)); CHECK(flags & 0x2000); DWORD *copy = NULL; OK(e->CopyDataBlock(0xA0001234, (void **)&copy)); CHECK(copy && copy[0] == 12 && copy[2] == 77); LocalFree(copy);
    OK(e->RemoveDataBlock(0xA0001234)); CHECK(FAILED(e->CopyDataBlock(0xA0001234, (void **)&copy)) && !copy);
    // In a stream it is one thing among others.
    P<IStream> st; OK(CreateStreamOnHGlobal(NULL, TRUE, st.to())); P<IPersistStream> ps; OK(l->QueryInterface(IID_IPersistStream, ps.any())); OK(st->Write("before", 6, NULL)); OK(ps->Save(st, TRUE)); OK(st->Write("after", 5, NULL)); LARGE_INTEGER six; six.QuadPart = 6; OK(st->Seek(six, STREAM_SEEK_SET, NULL));
    P<IShellLinkW> k; OK(make(CLSID_ShellLink, k)); P<IPersistStream> pk; OK(k->QueryInterface(IID_IPersistStream, pk.any())); OK(pk->Load(st)); char rest[6] = {}; OK(st->Read(rest, 5, NULL)); CHECK(!strcmp(rest, "after")); OK(k->GetArguments(t, MAX_PATH)); NAMED(t, L"/c exit");
    ULARGE_INTEGER most; OK(pk->GetSizeMax(&most)); IS(most.QuadPart, bytes.size());
}

static const Test tests[] = { { "folders", test_folders }, { "items", test_items }, { "operations", test_operations }, { "lists", test_lists }, { "icons", test_icons }, { "links", test_links }, { "small", test_small } };
int main(int n, char **v) { CoInitialize(NULL); int r = run_all(tests, sizeof tests / sizeof *tests, n, v); CoUninitialize(); return r; }
