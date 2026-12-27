// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/urls/program.c PORT: urlmon's downloads, streams and MIME types, and the DLLs that only say what isn't there.

#define COBJMACROS
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <initguid.h>
#include <urlmon.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <winldap.h>
#include <lm.h>
#include <stdio.h>
#include <wchar.h>

static int checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; printf("FAIL line %d (error %lu): ", __LINE__, GetLastError()); printf(__VA_ARGS__); printf("\n"); } } while (0)

// A callback that counts what it hears, and may give up.
static ULONG refs = 1, calls, begins, ends, last, most, limit;
static HRESULT STDMETHODCALLTYPE query(IBindStatusCallback *t, REFIID i, void **o) { if (IsEqualGUID(i, &IID_IUnknown) || IsEqualGUID(i, &IID_IBindStatusCallback)) { *o = t; refs++; return S_OK; } *o = NULL; return E_NOINTERFACE; }
static ULONG STDMETHODCALLTYPE add(IBindStatusCallback *t) { return ++refs; }
static ULONG STDMETHODCALLTYPE drop(IBindStatusCallback *t) { return --refs; }
static HRESULT STDMETHODCALLTYPE start(IBindStatusCallback *t, DWORD r, IBinding *b) { return S_OK; }
static HRESULT STDMETHODCALLTYPE priority(IBindStatusCallback *t, LONG *p) { return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE low(IBindStatusCallback *t, DWORD r) { return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE progress(IBindStatusCallback *t, ULONG p, ULONG m, ULONG code, LPCWSTR text) {
    calls++; begins += code == BINDSTATUS_BEGINDOWNLOADDATA; ends += code == BINDSTATUS_ENDDOWNLOADDATA; last = p; most = m;
    return limit && p >= limit ? E_ABORT : S_OK;
}
static HRESULT STDMETHODCALLTYPE stop(IBindStatusCallback *t, HRESULT r, LPCWSTR e) { return S_OK; }
static HRESULT STDMETHODCALLTYPE info(IBindStatusCallback *t, DWORD *f, BINDINFO *i) { return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE data(IBindStatusCallback *t, DWORD f, DWORD n, FORMATETC *e, STGMEDIUM *m) { return S_OK; }
static HRESULT STDMETHODCALLTYPE object(IBindStatusCallback *t, REFIID i, IUnknown *u) { return S_OK; }
static IBindStatusCallbackVtbl table = { query, add, drop, start, priority, low, progress, stop, info, data, object };
static IBindStatusCallback callback = { &table };

static DWORD size_of(const wchar_t *path, BOOL *right) {
    HANDLE h = CreateFileW(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return ~0u;
    static BYTE b[400000]; DWORD n = 0;
    ReadFile(h, b, sizeof b, &n, NULL); CloseHandle(h);
    *right = TRUE;
    if (n == 300000) for (DWORD i = 0; i < n; i++) if (b[i] != (BYTE)(i * 7 + i / 251)) { *right = FALSE; break; }
    return n;
}
static BOOL mime(const wchar_t *url, const void *bytes, DWORD n, const wchar_t *said, DWORD flags, const wchar_t *want) {
    LPWSTR out = NULL;
    HRESULT r = FindMimeFromData(NULL, url, (void *)bytes, n, said, flags, &out, 0);
    BOOL good = r == S_OK && !wcscmp(out, want);
    if (!good) printf("%lx %ls instead of %ls\n", r, out ? out : L"nothing", want);
    CoTaskMemFree(out);
    return good;
}

// Of a URI the properties that are asked for, in the order of Uri_PROPERTY: "?" one that it doesn't have, NULL one that isn't looked at.
static HRESULT make(const wchar_t *text, DWORD flags, IUri **uri) {
    static HRESULT (WINAPI *create)(LPCWSTR, DWORD, DWORD_PTR, IUri **);
    if (!create) create = (void *)GetProcAddress(LoadLibraryA("urlmon.dll"), "CreateUri");
    *uri = (IUri *)8;
    return create ? create(text, flags, 0, uri) : E_NOTIMPL;
}
static BOOL has(const wchar_t *text, DWORD flags, DWORD property, const wchar_t *want) {
    IUri *u; BSTR t = NULL; DWORD n = 9; BOOL is = 9; HRESULT r = make(text, flags, &u);
    if (r != S_OK) { printf("%ls: %lx\n", text, r); return FALSE; }
    r = IUri_GetPropertyBSTR(u, property, &t, 0);
    HRESULT size = IUri_GetPropertyLength(u, property, &n, 0); IUri_HasProperty(u, property, &is);
    BOOL good = t && (wcscmp(want, L"?") ? r == S_OK && is && !wcscmp(t, want) : r == S_FALSE && !is && !*t) && size == r && n == wcslen(t);
    if (!good) printf("%ls has %lu as %ls (%lx, %lu), not %ls\n", text, property, t ? t : L"nothing", r, n, want);
    SysFreeString(t); IUri_Release(u);
    return good;
}
static void uris(void) {
    const wchar_t *full = L"ftp://username:password@hostn%61me.domain.com:8080/path/file.ext?query#fragment";
    static const wchar_t *const parts[] = { L"ftp://username:password@hostname.domain.com:8080/path/file.ext?query#fragment", L"username:password@hostname.domain.com:8080", L"ftp://hostname.domain.com:8080/path/file.ext?query#fragment", L"domain.com", L".ext", L"#fragment",
        L"hostname.domain.com", L"password", L"/path/file.ext", L"/path/file.ext?query", L"?query", L"ftp://username:password@hostn%61me.domain.com:8080/path/file.ext?query#fragment", L"ftp", L"username:password", L"username" };
    for (DWORD i = 0; i < 15; i++) CHECK(has(full, Uri_CREATE_CANONICALIZE, i, parts[i]), "property %lu", i);
    IUri *u, *v; DWORD n = 9; BSTR t = NULL; BOOL same = 9;
    CHECK(make(full, 0, &u) == S_OK && IUri_GetHostType(u, &n) == S_OK && n == Uri_HOST_DNS && IUri_GetPort(u, &n) == S_OK && n == 8080 && IUri_GetScheme(u, &n) == S_OK && n == URL_SCHEME_FTP, "its numbers");
    CHECK(IUri_GetPropertyDWORD(u, Uri_PROPERTY_HOST, &n, 0) == E_INVALIDARG && IUri_GetPropertyBSTR(u, Uri_PROPERTY_PORT, &t, 0) == E_INVALIDARG && IUri_GetZone(u, &n) == E_NOTIMPL, "what isn't of a kind");
    CHECK(IUri_GetPropertyBSTR(u, Uri_PROPERTY_DISPLAY_URI, &t, Uri_DISPLAY_NO_FRAGMENT) == S_OK && !wcscmp(t, L"ftp://hostname.domain.com:8080/path/file.ext?query"), "without the fragment"); SysFreeString(t);
    CHECK(IUri_GetProperties(u, &n) == S_OK && n == (1u << 18) - 1, "all of them: %lx", n);
    CHECK(make(L"FTP://username:password@HOSTNAME.domain.com:8080/path/./file.ext?query#fragment", 0, &v) == S_OK && IUri_IsEqual(u, v, &same) == S_OK && same, "the same one"); IUri_Release(v);
    CHECK(make(L"ftp://hostname.domain.com/", 0, &v) == S_OK && IUri_IsEqual(u, v, &same) == S_OK && !same && IUri_GetPort(v, &n) == S_OK && n == 21, "another one"); IUri_Release(v);
    CHECK(IUri_Release(u) == 0, "its count");
    // The page's own examples.
    CHECK(has(L"hTTp://us%45r%3Ainfo@examp%4CE.com:80/path/a/b/./c/../%2E%2E/Forbidden`<|> Characters", Uri_CREATE_CANONICALIZE, 0, L"http://usEr%3Ainfo@example.com/path/a/Forbidden%60%3C%7C%3E%20Characters"), "the usual form");
    CHECK(has(L"C:\\Windows\\My Documents 100%20\\file.txt", Uri_CREATE_ALLOW_IMPLICIT_FILE_SCHEME, 0, L"file:///C:/Windows/My%20Documents%20100%2520/file.txt"), "a path");
    CHECK(has(L"\\\\server\\share\\My Documents 100%20\\file.txt", Uri_CREATE_ALLOW_IMPLICIT_FILE_SCHEME, 0, L"file://server/share/My%20Documents%20100%2520/file.txt"), "a server's path");
    CHECK(has(L"C:\\Windows\\My Documents 100%20\\file.txt", Uri_CREATE_ALLOW_IMPLICIT_FILE_SCHEME | Uri_CREATE_FILE_USE_DOS_PATH, 0, L"file://C:\\Windows\\My Documents 100%20\\file.txt"), "a path of the older form");
    CHECK(has(L"\\\\server\\share\\My Documents 100%20\\file.txt", Uri_CREATE_ALLOW_IMPLICIT_FILE_SCHEME | Uri_CREATE_FILE_USE_DOS_PATH, 0, L"file://\\\\server\\share\\My Documents 100%20\\file.txt"), "a server's of the older form");
    CHECK(has(L"http://co.uk/", 0, Uri_PROPERTY_DOMAIN, L"?") && has(L"http://example/", 0, Uri_PROPERTY_DOMAIN, L"?") && has(L"http://www.a.co.uk/", 0, Uri_PROPERTY_DOMAIN, L"a.co.uk"), "domains");
    // RFC 3986's.
    CHECK(has(L"http://a/b/c/../../../g", 0, 0, L"http://a/g") && has(L"http://a/b/c/..", 0, 0, L"http://a/b/") && has(L"http://a?x=%41", 0, 0, L"http://a/?x=A") && has(L"http://a?x=%41", Uri_CREATE_NO_DECODE_EXTRA_INFO, 0, L"http://a/?x=%41"), "dots and queries");
    CHECK(has(L"http://[2001:DB8:0:0::7]:8080/", 0, Uri_PROPERTY_AUTHORITY, L"[2001:db8::7]:8080") && has(L"mailto:John.Doe@example.com", 0, 0, L"mailto:John.Doe@example.com") && has(L"urn:oasis:names", 0, Uri_PROPERTY_PATH, L"oasis:names") && has(L"javascript:a(\"b c\")", 0, 0, L"javascript:a(\"b c\")"), "other schemes");
    CHECK(has(L"http://a/b?c#d", Uri_CREATE_NOFRAG, Uri_PROPERTY_QUERY, L"?c#d") && has(L"http://a/b#d", Uri_CREATE_NOFRAG, Uri_PROPERTY_FRAGMENT, L"#d") && has(L" http://a/\r\nb ", 0, Uri_PROPERTY_PATH, L"/b") && has(L"HTTP://A:80/%41 b", Uri_CREATE_NO_CANONICALIZE, Uri_PROPERTY_PATH, L"/%41 b"), "flags");
    CHECK(has(L"../b?c", Uri_CREATE_ALLOW_RELATIVE, 0, L"?") && has(L"../b?c", Uri_CREATE_ALLOW_RELATIVE, Uri_PROPERTY_PATH_AND_QUERY, L"../b?c") && has(L"a.b:80/c", Uri_CREATE_ALLOW_IMPLICIT_WILDCARD_SCHEME, 0, L"*:a.b:80/c"), "without a scheme");
    CHECK(make(L"../b", 0, &u) == INET_E_INVALID_URL && !u && make(L"C:\\a", Uri_CREATE_ALLOW_RELATIVE, &u) == INET_E_INVALID_URL && make(L"http://", 0, &u) == INET_E_INVALID_URL && make(L"http://a b/", 0, &u) == INET_E_INVALID_URL && make(L"http://a:99999/", 0, &u) == INET_E_INVALID_URL, "none of them a URI");
    CHECK(make(L"http://a", Uri_CREATE_DECODE_EXTRA_INFO | Uri_CREATE_NO_DECODE_EXTRA_INFO, &u) == E_INVALIDARG && make(L"http://a", Uri_CREATE_ALLOW_RELATIVE | Uri_CREATE_ALLOW_IMPLICIT_WILDCARD_SCHEME, &u) == E_INVALIDARG && make(NULL, 0, &u) == E_INVALIDARG && !u, "flags that conflict");
    HRESULT (WINAPI *with)(LPCWSTR, LPCWSTR, DWORD, DWORD_PTR, IUri **) = (void *)GetProcAddress(GetModuleHandleA("urlmon.dll"), "CreateUriWithFragment");
    CHECK(with && with(L"http://a/#b", L"c", 0, 0, &u) == E_INVALIDARG && with(L"http://a/", L"#c", 0, 0, &u) == S_OK && IUri_GetAbsoluteUri(u, &t) == S_OK && !wcscmp(t, L"http://a/#c"), "a fragment of its own");
    if (u) { SysFreeString(t); IUri_Release(u); }
}

int main(int argc, char **argv) {
    wchar_t base[60], u[200], cached[MAX_PATH]; char a[200], narrow[MAX_PATH]; BOOL right = FALSE; const wchar_t *to = L"C:\\ProgramData\\got.bin";
    CoInitialize(NULL);
    swprintf(base, 60, L"http://127.0.0.1:%hs", argv[1]);
#define AT(path) (swprintf(u, 200, L"%ls" path, base), u)
    HRESULT r = URLDownloadToFileW(NULL, AT(L"/big"), to, 0, &callback);
    CHECK(r == S_OK && size_of(to, &right) == 300000 && right, "a file: %lx", r);
    CHECK(calls > 3 && begins == 1 && ends == 1 && last == 300000 && most == 300000 && refs == 1, "its callback: %lu calls, %lu of %lu", calls, last, most);
    CHECK(URLDownloadToFileW(NULL, AT(L"/moved"), to, 0, NULL) == S_OK && size_of(to, &right) == 13, "one that moved");
    CHECK(URLDownloadToFileW(NULL, AT(L"/empty"), to, 0, NULL) == S_OK && size_of(to, &right) == 0, "one with nothing in it");
    r = URLDownloadToFileW(NULL, AT(L"/none"), to, 0, NULL);
    CHECK(r == INET_E_OBJECT_NOT_FOUND && GetFileAttributesW(to) == INVALID_FILE_ATTRIBUTES, "one that isn't there: %lx", r);
    limit = 1; r = URLDownloadToFileW(NULL, AT(L"/big"), to, 0, &callback); limit = 0;
    CHECK(r == E_ABORT, "given up: %lx", r);
    CHECK(FAILED(URLDownloadToFileW(NULL, L"http://127.0.0.1:1/x", to, 0, NULL)) && FAILED(URLDownloadToFileW(NULL, L"no url", to, 0, NULL)), "no server, and no URL");
    sprintf(a, "http://127.0.0.1:%s/small", argv[1]);
    CHECK(URLDownloadToFileA(NULL, a, "C:\\ProgramData\\got.bin", 0, NULL) == S_OK && size_of(to, &right) == 13, "in the A form");
    CHECK(URLDownloadToCacheFileW(NULL, AT(L"/small"), cached, MAX_PATH, 0, NULL) == S_OK && size_of(cached, &right) == 13, "in the cache: %ls", cached);
    CHECK(URLDownloadToCacheFileA(NULL, a, narrow, MAX_PATH, 0, NULL) == S_OK && GetFileAttributesA(narrow) != INVALID_FILE_ATTRIBUTES, "in the A form");
    IStream *s = NULL; ULONG n = 0;
    CHECK(URLOpenBlockingStreamW(NULL, AT(L"/small"), &s, 0, &callback) == S_OK && s && IStream_Read(s, a, 100, &n) == S_FALSE + 0 * n || n == 13, "a stream: %lu", n);
    CHECK(n == 13 && !memcmp(a, "seven of nine", 13), "its bytes");
    if (s) IStream_Release(s);
    CHECK(URLOpenBlockingStreamW(NULL, AT(L"/none"), &s, 0, NULL) == INET_E_OBJECT_NOT_FOUND && !s, "no stream");
    CHECK(IsValidURL(NULL, L"http://a/b", 0) == S_OK && IsValidURL(NULL, L"a/b", 0) == S_FALSE, "IsValidURL");
    DWORD count = 0;
    CHECK(CoInternetCombineUrl(L"http://a/b/c", L"../d", 0, u, 200, &count, 0) == S_OK && !wcscmp(u, L"http://a/d") && count == 10, "CoInternetCombineUrl: %ls", u);
    CHECK(CoInternetIsFeatureEnabled(FEATURE_LOCALMACHINE_LOCKDOWN, GET_FEATURE_FROM_PROCESS) == S_FALSE, "a feature");
    static const BYTE png[] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0 }, odd[] = { 1, 2, 3, 0, 5 };
    CHECK(mime(NULL, png, sizeof png, NULL, 0, L"image/x-png") && mime(L"a.txt", png, sizeof png, NULL, FMFD_RETURNUPDATEDIMGMIMES, L"image/png"), "a picture");
    CHECK(mime(NULL, " <!DOCTYPE HTML><p>", 19, NULL, 0, L"text/html") && mime(NULL, "plain", 5, NULL, 0, L"text/plain") && mime(NULL, odd, 5, NULL, 0, L"application/octet-stream"), "text and not");
    CHECK(mime(L"http://a/b.x", "a{}", 3, L"text/css", 0, L"text/css") && mime(NULL, "MZ..", 4, NULL, 0, L"application/x-msdownload"), "what the server says");
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Classes\\.mastmime", L"Content Type", REG_SZ, L"application/x-mast", 38);
    CHECK(mime(L"http://a/b.mastmime?c=d.txt", NULL, 0, NULL, 0, L"application/x-mast"), "an extension's");

    uris();

    LDAP *l = ldap_initA("localhost", 389);
    CHECK(!l && GetLastError() == ERROR_DS_SERVER_DOWN && LdapGetLastError() == LDAP_SERVER_DOWN && LdapMapErrorToWin32(LDAP_SERVER_DOWN) == ERROR_DS_SERVER_DOWN, "LDAP");
    HMODULE h = LoadLibraryA("wldap32.dll");
    CHECK(GetProcAddress(h, (char *)46) && GetProcAddress(h, (char *)301), "by number");
    void *p = NULL; NET_API_STATUS (WINAPI *join)(LPCWSTR, LPWSTR *, NETSETUP_JOIN_STATUS *) = (void *)GetProcAddress(LoadLibraryA("wkscli.dll"), "NetGetJoinInformation"), (WINAPI *give)(void *) = (void *)GetProcAddress(LoadLibraryA("netutils.dll"), "NetApiBufferFree");
    NETSETUP_JOIN_STATUS status;
    CHECK(join && give && !join(NULL, (LPWSTR *)&p, &status) && p && !give(p), "netapi32's parts");
    HRESULT (WINAPI *folder)(HWND, int, HANDLE, DWORD, LPWSTR) = (void *)GetProcAddress(LoadLibraryA("shfolder.dll"), "SHGetFolderPathW");
    CHECK(folder && folder(NULL, CSIDL_SYSTEM, NULL, 0, u) == S_OK && !_wcsicmp(u, L"C:\\Windows\\system32"), "shfolder: %ls", u);
    CHECK(LoadLibraryA("avicap32.dll") && LoadLibraryA("hhctrl.ocx") && LoadLibraryA("msctf.dll") && LoadLibraryA("dsrole.dll") && LoadLibraryA("logoncli.dll") && LoadLibraryA("samcli.dll") && LoadLibraryA("srvcli.dll"), "the others");
    printf("urls, %d bits: %d checks, %d failed\n", (int)sizeof(void *) * 8, checks, failed);
    return failed != 0;
}
