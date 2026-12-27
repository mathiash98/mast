// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// urlmon's CreateUri and its IUri, from Microsoft's pages of both and RFC 3986. urlmon.dll forwards them to masturi.dll,
// which is no DLL of Windows'.
// Partial: Internet Explorer's settings aren't read, and percent-encoded letters beyond ASCII stay as they are. Which names
// anyone can register under a country isn't known but for the usual ones, as co.uk.
#include "automation.hpp"
#include <arpa/inet.h>
#include <optional>

using Text = std::u16string;
using View = std::u16string_view;

struct IUri : IUnknown {
    virtual HRESULT GetPropertyBSTR(DWORD property, mbi::out<WCHAR *> out, DWORD flags) = 0;
    virtual HRESULT GetPropertyLength(DWORD property, DWORD *out, DWORD flags) = 0;
    virtual HRESULT GetPropertyDWORD(DWORD property, DWORD *out, DWORD flags) = 0;
    virtual HRESULT HasProperty(DWORD property, BOOL *out) = 0;
#define TEXTS(X) X(GetAbsoluteUri, 0) X(GetAuthority, 1) X(GetDisplayUri, 2) X(GetDomain, 3) X(GetExtension, 4) X(GetFragment, 5) X(GetHost, 6) X(GetPassword, 7) X(GetPath, 8) X(GetPathAndQuery, 9) X(GetQuery, 10) X(GetRawUri, 11) \
    X(GetSchemeName, 12) X(GetUserInfo, 13) X(GetUserName, 14)
#define NUMBERS(X) X(GetHostType, 15) X(GetPort, 16) X(GetScheme, 17) X(GetZone, 18)
#define X(name, number) virtual HRESULT name(mbi::out<WCHAR *> out) = 0;
    TEXTS(X)
#undef X
#define X(name, number) virtual HRESULT name(DWORD *out) = 0;
    NUMBERS(X)
#undef X
    virtual HRESULT GetProperties(DWORD *out) = 0;
    virtual HRESULT IsEqual(IUri *other, BOOL *out) = 0;
};
MBI_FORWARD(IUri)
MBI_INTERFACE(IUri, IUnknown, "A39EE748-6A27-4817-A6F2-13914BEF5890", GetPropertyBSTR, GetPropertyLength, GetPropertyDWORD, HasProperty, GetAbsoluteUri, GetAuthority, GetDisplayUri, GetDomain, GetExtension, GetFragment, GetHost, GetPassword, GetPath,
    GetPathAndQuery, GetQuery, GetRawUri, GetSchemeName, GetUserInfo, GetUserName, GetHostType, GetPort, GetScheme, GetZone, GetProperties, IsEqual)

namespace {

constexpr HRESULT INVALID_URL = hr(0x800C0002);
enum : DWORD { ABSOLUTE, AUTHORITY, DISPLAY, DOMAIN_NAME, EXTENSION, FRAGMENT, HOST, PASSWORD, PATH, PATH_AND_QUERY, QUERY, RAW, SCHEME_NAME, USER_INFO, USER_NAME, HOST_TYPE, PORT, SCHEME, ZONE, PROPERTIES };
enum : DWORD { ALLOW_RELATIVE = 1, IMPLICIT_WILDCARD = 2, IMPLICIT_FILE = 4, NO_FRAGMENT = 8, NO_CANONICALIZE = 0x10, DOS_PATH = 0x20, DECODE_EXTRA = 0x40, NO_DECODE_EXTRA = 0x80, CANONICALIZE = 0x100, CRACK = 0x200, NO_CRACK = 0x400,
    PRE_PROCESS = 0x800, NO_PRE_PROCESS = 0x1000, IE_SETTINGS = 0x2000, NO_IE_SETTINGS = 0x4000, NO_ENCODE = 0x8000 };
enum : DWORD { DISPLAY_NO_FRAGMENT = 1, PUNYCODE_HOST = 2, DISPLAY_HOST = 4 };
enum : DWORD { HOST_UNKNOWN, HOST_DNS, HOST_IPV4, HOST_IPV6, HOST_IDN };

// The schemes of URL_SCHEME, with the port of those that have a server. `opaque`: what follows isn't a path.
struct Known { const char16_t *name; DWORD number; int port; bool opaque; };
constexpr DWORD FILE_SCHEME = 9, WILDCARD = 23;
const Known schemes[] = {
    { u"ftp", 1, 21, false }, { u"http", 2, 80, false }, { u"gopher", 3, 70, false }, { u"mailto", 4, 0, false }, { u"news", 5, 0, false }, { u"nntp", 6, 119, false }, { u"telnet", 7, 23, false }, { u"wais", 8, 210, false },
    { u"file", FILE_SCHEME, 0, false }, { u"mk", 10, 0, true }, { u"https", 11, 443, false }, { u"shell", 12, 0, true }, { u"snews", 13, 563, false }, { u"local", 14, 0, true }, { u"javascript", 15, 0, true }, { u"vbscript", 16, 0, true },
    { u"about", 17, 0, true }, { u"res", 18, 0, false }, { u"*", WILDCARD, 0, false },
};
const Known *known(const Text &name) { for (auto &k : schemes) if (name == k.name) return &k; return nullptr; }

bool letter(char16_t c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
bool digit(char16_t c) { return c >= '0' && c <= '9'; }
int hex(char16_t c) { return digit(c) ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
bool unreserved(char16_t c) { return letter(c) || digit(c) || c == '-' || c == '.' || c == '_' || c == '~'; }
bool reserved(char16_t c) { return c && c < 128 && strchr(":/?#[]@!$&'()*+,;=", c); }
bool slash(char16_t c) { return c == '/' || c == '\\'; }
bool drive(View t) { return t.size() > 1 && letter(t[0]) && t[1] == ':' && (t.size() == 2 || slash(t[2])); }
void encode(Text &to, char16_t c) { static const char digits[] = "0123456789ABCDEF"; to += u'%'; to += static_cast<char16_t>(digits[c >> 4]); to += static_cast<char16_t>(digits[c & 15]); }

// %XX of unreserved characters are those, and what no URI may have becomes %XX.
Text usual(View t, bool encoding) {
    Text out;
    for (size_t i = 0; i < t.size(); i++) {
        char16_t c = t[i];
        if (c == '%' && i + 2 < t.size() && hex(t[i + 1]) >= 0 && hex(t[i + 2]) >= 0) {
            auto is = static_cast<char16_t>(hex(t[i + 1]) * 16 + hex(t[i + 2]));
            if (unreserved(is)) { out += is; i += 2; } else out += c;
        } else if (c >= 128 || c == '%' || unreserved(c) || reserved(c) || !encoding) out += c;
        else encode(out, c);
    }
    return out;
}
Text decoded(View t) {
    std::string bytes;
    for (size_t i = 0; i < t.size(); i++) {
        if (t[i] == '%' && i + 2 < t.size() && hex(t[i + 1]) >= 0 && hex(t[i + 2]) >= 0) { bytes += static_cast<char>(hex(t[i + 1]) * 16 + hex(t[i + 2])); i += 2; }
        else { size_t n = t[i] >= 0xD800 && t[i] < 0xDC00 && i + 1 < t.size() ? 2 : 1; bytes += narrow(Text(t.substr(i, n)).c_str()); i += n - 1; }
    }
    return widen(bytes);
}
// RFC 3986, 5.2.4.
Text without_dots(View path) {
    std::vector<View> parts;
    bool root = !path.empty() && path[0] == '/', open = false;      // whether it ends with a slash
    for (size_t i = root ? 1 : 0; i <= path.size();) {
        size_t end = std::min(path.find(u'/', i), path.size());
        View part = path.substr(i, end - i);
        bool last = end == path.size();
        open = false;
        if (part == u"." || part == u"..") { if (part.size() == 2 && !parts.empty()) parts.pop_back(); open = last; }
        else parts.push_back(part);
        i = end + 1;
    }
    Text out = root ? u"/" : u"";
    for (size_t i = 0; i < parts.size(); i++) { out += parts[i]; if (i + 1 < parts.size() || open) out += u'/'; }
    return out;
}
Text idn(const char *function, const Text &t) {
    WCHAR room[512];
    int n = program<int>("kernel32.dll", function, DWORD(0), mbi::in<WCHAR, mbi::times(2)>{ t.c_str() }, static_cast<int>(t.size()), mbi::out<WCHAR, mbi::times(4)>{ room }, 511);
    return n > 0 ? Text(room, static_cast<size_t>(n)) : t;
}
bool wide(View t) { return std::any_of(t.begin(), t.end(), [](char16_t c) { return c >= 128; }); }

struct Parts {
    bool relative = false, hosted = false, opaque = false, legacy = false;
    Text raw, scheme, user, host, path, query, fragment;
    std::optional<Text> password;
    bool with_user = false;
    const Known *kind = nullptr;
    DWORD type = HOST_UNKNOWN;
    int port = -1;                              // the one that isn't the scheme's own
};

bool read_host(Parts &p, View t, bool usual_form) {
    if (!t.empty() && t[0] == '[') {
        in6_addr a;
        std::string s = narrow(Text(t.substr(1, t.size() - 2)).c_str());
        char room[INET6_ADDRSTRLEN];
        if (t.back() != ']' || inet_pton(AF_INET6, s.c_str(), &a) != 1) return false;
        p.type = HOST_IPV6;
        p.host = usual_form ? u"[" + widen(inet_ntop(AF_INET6, &a, room, sizeof room)) + u"]" : Text(t);
        return true;
    }
    for (char16_t c : t) if (c <= 32 || c == 127 || c == '[' || c == ']' || (c < 128 && strchr("\"<>\\^`{|}", c))) return false;
    Text h = lower(usual(t, false));
    // Four numbers are an address; other forms of one are only in the usual form.
    in_addr four;
    if (!h.empty() && digit(h[0]) && !wide(h) && inet_aton(narrow(h.c_str()).c_str(), &four)) {
        p.type = HOST_IPV4;
        p.host = usual_form ? widen(inet_ntoa(four)) : Text(t);
        return true;
    }
    if (h.starts_with(u"xn--") || h.find(u".xn--") != Text::npos) h = idn("IdnToUnicode", h);
    p.type = h.empty() ? HOST_UNKNOWN : wide(h) ? HOST_IDN : HOST_DNS;
    p.host = usual_form ? h : Text(t);
    return true;
}
bool read_authority(Parts &p, View t, bool usual_form, bool encoding) {
    p.hosted = true;
    if (size_t at = t.rfind(u'@'); at != View::npos) {
        View who = t.substr(0, at);
        size_t colon = who.find(u':');
        auto form = [&](View v) { return usual_form ? usual(v, encoding) : Text(v); };
        p.with_user = true;
        p.user = form(who.substr(0, colon));
        if (colon != View::npos) p.password = form(who.substr(colon + 1));
        t = t.substr(at + 1);
    }
    size_t colon = t.rfind(u':');
    if (colon != View::npos && t.find(u']', colon) == View::npos) {
        int port = 0;
        for (char16_t c : t.substr(colon + 1)) { if (!digit(c) || port > 6553) return false; port = 10 * port + c - '0'; }
        if (port > 65535) return false;
        bool own = colon + 1 == t.size() || (p.kind && p.kind->port == port);
        if (!own) p.port = port;
        t = t.substr(0, colon);
    }
    return read_host(p, t, usual_form);
}
// A path of Windows as the path, and the host, of a file's URI.
bool read_dos(Parts &p, View t, DWORD flags) {
    Text path;
    if (t.size() > 1 && slash(t[0]) && slash(t[1])) {
        size_t end = std::min(t.find_first_of(u"\\/", 2), t.size());
        if (end == 2 || !read_host(p, t.substr(2, end - 2), true)) return false;
        t = t.substr(end);
    } else path = u"/";
    p.hosted = true;
    for (char16_t c : t) if (slash(c)) path += u'/'; else if (c == '%' || c == '?' || c == '#' || (c < 128 && !unreserved(c) && !reserved(c) && !(flags & NO_ENCODE))) encode(path, c); else path += c;
    p.path = flags & NO_CANONICALIZE ? path : without_dots(path);
    if (p.path.empty()) p.path = u"/";
    return true;
}

HRESULT read(Parts &p, const Text &given, DWORD flags) {
    const DWORD pairs[][2] = { { ALLOW_RELATIVE, IMPLICIT_WILDCARD }, { DECODE_EXTRA, NO_DECODE_EXTRA }, { CANONICALIZE, NO_CANONICALIZE }, { CRACK, NO_CRACK }, { PRE_PROCESS, NO_PRE_PROCESS }, { IE_SETTINGS, NO_IE_SETTINGS } };
    for (auto &two : pairs) if ((flags & two[0]) && (flags & two[1])) return E_INVALIDARG;
    bool form = !(flags & NO_CANONICALIZE), encoding = !(flags & NO_ENCODE), extra = flags & (DECODE_EXTRA | NO_DECODE_EXTRA) ? (flags & DECODE_EXTRA) != 0 : form;
    p.raw = given;
    Text clean;
    if (flags & NO_PRE_PROCESS) clean = given;
    else {
        size_t from = 0, to = given.size();
        while (from < to && given[from] <= 32) from++;
        while (to > from && given[to - 1] <= 32) to--;
        for (; from < to; from++) if (given[from] >= 32) clean += given[from];
    }
    View t = clean;
    bool path = drive(t) || (t.size() > 1 && t[0] == '\\' && t[1] == '\\');
    size_t colon = 0;
    if (!path) {
        // RFC 3986, 3.1.
        if (t.starts_with(u"*:")) colon = 1;
        else if (!t.empty() && letter(t[0])) { while (colon < t.size() && (letter(t[colon]) || digit(t[colon]) || t[colon] == '+' || t[colon] == '-' || t[colon] == '.')) colon++; if (colon == t.size() || t[colon] != ':') colon = 0; }
    }
    if (path) {
        // Whether a path is a URI is for the flag to say: none of the others takes it for something else.
        if (!(flags & IMPLICIT_FILE)) return INVALID_URL;
        p.scheme = u"file";
        p.kind = known(p.scheme);
        p.legacy = flags & DOS_PATH;
        return read_dos(p, t, flags) ? S_OK : INVALID_URL;
    }
    // "server:80/path" has no scheme if a wildcard may stand for one.
    if (colon && flags & IMPLICIT_WILDCARD && colon + 1 < t.size() && digit(t[colon + 1]) && !known(lower(Text(t.substr(0, colon))))) colon = 0;
    bool wildcard = false;
    if (colon) {
        Text name(t.substr(0, colon));
        p.kind = known(lower(name));
        p.scheme = form || p.kind ? lower(name) : name;
        t = t.substr(colon + 1);
        wildcard = p.kind && p.kind->number == WILDCARD;
        p.opaque = p.kind ? p.kind->opaque : (flags & NO_CRACK) != 0;
        if (p.kind && p.kind->number == FILE_SCHEME) {
            p.legacy = flags & DOS_PATH;
            // The older form, which is a path as it stands.
            View after = t.starts_with(u"//") ? t.substr(2) : t;
            if (drive(after) || after.starts_with(u"\\\\")) return read_dos(p, after, flags) ? S_OK : INVALID_URL;
        }
    } else if (flags & IMPLICIT_WILDCARD) { p.scheme = u"*"; p.kind = known(p.scheme); wildcard = true; }
    else if (flags & ALLOW_RELATIVE) p.relative = true;
    else return INVALID_URL;

    // The fragment, and what is asked for.
    size_t mark = p.opaque ? View::npos : t.find(u'?'), end = t.find(u'#');
    if (mark != View::npos && end != View::npos && end < mark) mark = View::npos;
    if (mark != View::npos && flags & NO_FRAGMENT) end = View::npos;
    auto more = [&](View v) { return extra ? usual(v, encoding) : Text(v); };
    if (end != View::npos) { p.fragment = more(t.substr(end)); t = t.substr(0, end); }
    if (mark != View::npos) { p.query = more(t.substr(mark)); t = t.substr(0, mark); }
    if (p.opaque) { p.path = t; return S_OK; }

    // In the schemes of the web and in files a backslash is a slash.
    DWORD number = p.kind ? p.kind->number : 0;
    bool web = number == 1 || number == 2 || number == 11, back = web || number == 5 || number == 6 || number == 7 || number == 13 || number == FILE_SCHEME;
    Text turned(t);
    if (back) for (auto &c : turned) if (c == '\\') c = '/';
    t = turned;
    if (t.starts_with(u"//") || wildcard) {
        if (t.starts_with(u"//")) t = t.substr(2);
        size_t n = std::min(t.find(u'/'), t.size());
        if (!read_authority(p, t.substr(0, n), form, encoding)) return INVALID_URL;
        t = t.substr(n);
    }
    if ((web || wildcard) && p.host.empty()) return INVALID_URL;
    p.path = form ? usual(t, encoding) : Text(t);
    // A mail's address has no folders, and what is relative keeps its dots until it has a base.
    if (form && !p.relative && (p.hosted || p.path.starts_with(u"/"))) p.path = without_dots(p.path);
    if (p.hosted && p.path.empty()) p.path = u"/";
    if (number == FILE_SCHEME && !p.path.starts_with(u"/")) p.path = u"/" + p.path;
    return S_OK;
}

class Uri final : public Object<IUri> {
    Parts p;
    Text host(DWORD flags) const { return flags & PUNYCODE_HOST && p.type == HOST_IDN ? idn("IdnToAscii", p.host) : p.host; }
    Text path() const {
        if (!p.legacy) return p.path;
        // As Windows has it: C:\folder, or \\server\share.
        Text t = decoded(p.path);
        for (auto &c : t) if (c == '/') c = '\\';
        if (!p.host.empty()) return u"\\\\" + p.host + t;
        return t.size() > 2 && t[2] == ':' ? t.substr(1) : t;
    }
    Text authority(DWORD flags, bool who) const {
        Text t;
        if (who && p.with_user) t = p.user + (p.password ? u":" + *p.password : u"") + u"@";
        t += host(flags);
        return p.port < 0 ? t : t + u":" + number(p.port);
    }
    Text whole(DWORD flags, bool who, bool fragment) const {
        Text t = p.relative ? u"" : p.scheme + u":";
        if (p.legacy) t += u"//";
        else if (p.hosted) t += (p.kind && p.kind->number == WILDCARD ? u"" : u"//") + authority(flags, who);
        return t + path() + p.query + (fragment ? p.fragment : u"");
    }
    static bool short_name(View t) { for (auto s : { u"co", u"com", u"net", u"org", u"gov", u"edu", u"ac", u"ne", u"or", u"go" }) if (t == s) return true; return false; }
    std::optional<Text> domain(DWORD flags) const {
        if (p.type != HOST_DNS && p.type != HOST_IDN) return {};
        size_t top = p.host.rfind(u'.');
        if (top == Text::npos || !top || top + 1 == p.host.size()) return {};
        size_t next = p.host.rfind(u'.', top - 1), begins = next == Text::npos ? 0 : next + 1;
        if (p.host.size() - top == 3 && short_name(View(p.host).substr(begins, top - begins))) {
            if (next == Text::npos || !next) return {};
            next = p.host.rfind(u'.', next - 1);
            begins = next == Text::npos ? 0 : next + 1;
        }
        Text t = p.host.substr(begins);
        return flags & PUNYCODE_HOST && wide(t) ? idn("IdnToAscii", t) : t;
    }
    std::optional<Text> text(DWORD property, DWORD flags) const {
        auto some = [](Text t) { return t.empty() ? std::optional<Text>() : std::optional<Text>(std::move(t)); };
        switch (property) {
            case ABSOLUTE: return p.relative ? std::optional<Text>() : whole(flags, true, true);
            case AUTHORITY: return p.hosted ? some(authority(0, true)) : some(u"");
            case DISPLAY: return some(whole(flags, !p.kind, !(flags & DISPLAY_NO_FRAGMENT)));
            case DOMAIN_NAME: return domain(flags);
            case EXTENSION: {
                if (p.opaque) return {};
                Text t = path();
                size_t dot = t.rfind(u'.'), folder = t.find_last_of(u"/\\");
                return dot == Text::npos || (folder != Text::npos && dot < folder) || dot + 1 == t.size() ? std::optional<Text>() : t.substr(dot);
            }
            case FRAGMENT: return some(p.fragment);
            case HOST: return some(host(flags));
            case PASSWORD: return p.password;
            case PATH: return some(path());
            case PATH_AND_QUERY: return some(path() + p.query);
            case QUERY: return some(p.query);
            case RAW: return p.raw;
            case SCHEME_NAME: return some(p.scheme);
            case USER_INFO: return p.with_user ? std::optional<Text>(p.user + (p.password ? u":" + *p.password : u"")) : std::nullopt;
            case USER_NAME: return p.with_user ? std::optional<Text>(p.user) : std::nullopt;
            default: return {};
        }
    }
    // A scheme's own port counts as one that the URI has.
    std::optional<DWORD> value(DWORD property) const {
        switch (property) {
            case HOST_TYPE: return p.host.empty() ? std::optional<DWORD>() : p.type;
            case PORT: return p.port >= 0 ? std::optional<DWORD>(p.port) : p.hosted && p.kind && p.kind->port ? std::optional<DWORD>(p.kind->port) : std::nullopt;
            case SCHEME: return p.relative ? std::optional<DWORD>() : p.kind ? p.kind->number : 0;
            default: return {};
        }
    }
    bool has(DWORD property) const { return property < HOST_TYPE ? text(property, 0).has_value() : value(property).has_value(); }
public:
    explicit Uri(Parts p) : p(std::move(p)) {}
    HRESULT GetPropertyBSTR(DWORD property, mbi::out<WCHAR *> out, DWORD flags) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (property >= HOST_TYPE) return E_INVALIDARG;
        auto t = text(property, flags);
        HRESULT r = give(out, t.value_or(u""));
        return r != S_OK ? r : t ? S_OK : S_FALSE;
    }
    HRESULT GetPropertyLength(DWORD property, DWORD *out, DWORD flags) override {
        if (!out || property >= HOST_TYPE) return E_INVALIDARG;
        auto t = text(property, flags);
        *out = t ? static_cast<DWORD>(t->size()) : 0;
        return t ? S_OK : S_FALSE;
    }
    HRESULT GetPropertyDWORD(DWORD property, DWORD *out, DWORD) override {
        if (!out || property < HOST_TYPE || property >= PROPERTIES) return E_INVALIDARG;
        auto v = value(property);
        *out = v.value_or(0);
        return property == ZONE ? E_NOTIMPL : v ? S_OK : S_FALSE;
    }
    HRESULT HasProperty(DWORD property, BOOL *out) override {
        if (!out || property >= PROPERTIES) return E_INVALIDARG;
        *out = has(property);
        return S_OK;
    }
#define X(name, number) HRESULT name(mbi::out<WCHAR *> out) override { return GetPropertyBSTR(number, out, 0); }
    TEXTS(X)
#undef X
#define X(name, number) HRESULT name(DWORD *out) override { return GetPropertyDWORD(number, out, 0); }
    NUMBERS(X)
#undef X
    // Each property's bit is its number's, as programs are compiled: the page's list of the flags is one place off.
    HRESULT GetProperties(DWORD *out) override {
        if (!out) return E_INVALIDARG;
        *out = 0;
        for (DWORD i = 0; i < PROPERTIES; i++) if (has(i)) *out |= 1u << i;
        return S_OK;
    }
    HRESULT IsEqual(IUri *other, BOOL *out) override {
        if (!out) return E_POINTER;
        *out = false;
        if (!other) return S_OK;
        // It may be an object of the program's own.
        DWORD property = p.relative ? RAW : ABSOLUTE;
        WCHAR *theirs = nullptr;
        HRESULT r = other->GetPropertyBSTR(property, { &theirs }, 0);
        BOOL relative = false;
        if (r == S_OK && p.relative) other->HasProperty(ABSOLUTE, &relative);
        if (r == S_OK && !relative) *out = same(text_of(theirs), *text(property, 0));
        free_bstr(theirs);
        return r < 0 ? r : S_OK;
    }
};

HRESULT make(mbi::wide uri, mbi::wide fragment, DWORD flags, uintptr_t reserved, IUri **out) {
    if (!out) return E_INVALIDARG;
    *out = nullptr;
    if (!uri || reserved) return E_INVALIDARG;
    Parts p;
    if (HRESULT r = read(p, uri.at, flags); r != S_OK) return r;
    if (fragment) {
        if (!p.fragment.empty()) return E_INVALIDARG;
        Text t = fragment.at;
        if (!t.starts_with(u"#")) t = u"#" + t;
        p.raw += t;
        p.fragment = flags & (NO_DECODE_EXTRA | NO_CANONICALIZE) && !(flags & DECODE_EXTRA) ? t : usual(t, !(flags & NO_ENCODE));
    }
    *out = new Uri(std::move(p));
    return S_OK;
}
HRESULT CreateUri(mbi::wide uri, DWORD flags, uintptr_t reserved, IUri **out) { return make(uri, { nullptr }, flags, reserved, out); }
HRESULT CreateUriWithFragment(mbi::wide uri, mbi::wide fragment, DWORD flags, uintptr_t reserved, IUri **out) { return make(uri, fragment, flags, reserved, out); }

} // namespace

std::vector<mbi_interface> uri_interfaces() { return { mbi::interface<IUri> }; }
const std::vector<mbi_export> &uri_exports() {
    static const std::vector<mbi_export> all = { MBI_EXPORT(CreateUri, CreateUri), MBI_EXPORT(CreateUriWithFragment, CreateUriWithFragment) };
    return all;
}
