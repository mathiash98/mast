// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/winrt/toast.cpp: XML documents and the notifications that are made of them. With MAST_TRAY_LOG the Mac shows none, and run.sh
// compares what it would have shown; a script clicks on the first.
#define _WIN32_WINNT 0x0A00
#include "winrt.h"

static void document(P &d) { d.to(); OK(make(L"Windows.Data.Xml.Dom.XmlDocument", d)); }
static HRESULT load(void *d, const wchar_t *text) { P io; OK(io.ask(d, I_XML_IO)); return call(io, 6, (Text)T(text)); }
static std::wstring xml(void *n) { P s; OK(s.ask(n, I_XML_SERIALIZER)); std::wstring w = words(s, 6); while (!w.empty() && w.back() <= L' ') w.pop_back(); return w; }
static std::wstring inner(void *n) { P s; OK(s.ask(n, I_XML_SERIALIZER)); return words(s, 7); }
static HRESULT one(void *n, const wchar_t *path, P &to) { P s; OK(s.ask(n, I_XML_SELECTOR)); return call(s, 6, (Text)T(path), to.to()); }

static void test_xml() {
    P d; document(d); OBJECT(d, L"Windows.Data.Xml.Dom.XmlDocument"); OK(load(d, L"<a x='1'><b>one</b><b>two</b><!--c--><d/></a>")); P doc; OK(doc.ask(d, I_XML_DOCUMENT));
    P root, again; OK(call(doc, 8, root.to())); OBJECT(root, L"Windows.Data.Xml.Dom.XmlElement"); OK(call(doc, 8, again.to())); CHECK(root.p == again.p); WORDS_ARE(words(root, 6), L"a"); WORDS_ARE(words(root, 7, (Text)T(L"x")), L"1"); WORDS_ARE(words(root, 7, (Text)T(L"y")), L"");
    P l, n; OK(call(doc, 16, (Text)T(L"b"), l.to())); OBJECT(l, L"Windows.Data.Xml.Dom.XmlNodeList"); IS(get<UINT32>(l, 6), 2); OK(call(l, 7, 1u, n.to())); WORDS_ARE(inner(n), L"two"); OK(call(l, 7, 2u, n.to())); CHECK(!n.p);
    P v; OK(v.ask(l, VIEW_NODE)); IS(get<UINT32>(v, 7), 2); void *many[4] = {}; UINT32 got = 0; OK(call(v, 9, 0u, 4u, many, &got)); IS(got, 2); for (void *m : many) release(m); IS(call(v, 6, 2u, n.to()), BOUNDS);
    P it, i; OK(it.ask(l, ITERABLE_NODE)); OK(call(it, 6, i.to())); CHECK(get<bool>(i, 7)); OK(call(i, 6, n.to())); WORDS_ARE(inner(n), L"one");
    // The children as they are now, also of a list that was there before.
    P r, kids, t, x; OK(r.ask(root, I_XML_NODE)); OK(call(r, 11, kids.to())); IS(get<UINT32>(kids, 6), 4); OK(call(doc, 11, (Text)T(L"<&"), t.to())); OBJECT(t, L"Windows.Data.Xml.Dom.XmlText"); P tn; OK(tn.ask(t, I_XML_NODE)); OK(call(r, 22, tn.p, x.to())); CHECK(x.p == tn.p); IS(get<UINT32>(kids, 6), 5);
    OK(call(r, 12, n.to())); OK(call(r, 21, n.p, x.to())); IS(get<UINT32>(kids, 6), 4); P first; OK(call(r, 12, first.to())); OK(call(r, 19, n.p, first.p, x.to())); WORDS_ARE(xml(d), L"<a x=\"1\"><b>one</b><b>two</b><!--c--><d/>&lt;&amp;</a>"); IS(call(r, 21, r.p, x.to()), E_INVALIDARG);
    // Attributes, by the element and by their map.
    OK(call(root, 8, (Text)T(L"y"), (Text)T(L"2"))); P m, a; OK(call(r, 16, m.to())); OBJECT(m, L"Windows.Data.Xml.Dom.XmlNamedNodeMap"); IS(get<UINT32>(m, 6), 2); OK(call(m, 8, (Text)T(L"y"), n.to())); OK(a.ask(n, I_XML_ATTRIBUTE)); WORDS_ARE(words(a, 8), L"2"); OK(call(a, 9, (Text)T(L"3"))); WORDS_ARE(words(root, 7, (Text)T(L"y")), L"3");
    P made_, mn; OK(call(doc, 14, (Text)T(L"z"), made_.to())); OBJECT(made_, L"Windows.Data.Xml.Dom.XmlAttribute"); OK(call(made_, 9, (Text)T(L"4"))); OK(mn.ask(made_, I_XML_NODE)); OK(call(m, 9, mn.p, x.to())); IS(get<UINT32>(m, 6), 3); OK(call(m, 10, (Text)T(L"y"), x.to())); IS(get<UINT32>(m, 6), 2); WORDS_ARE(words(root, 7, (Text)T(L"y")), L""); OK(call(m, 8, (Text)T(L"y"), n.to())); CHECK(!n.p);
    // Values are boxes, and only what has a value has one.
    P b, ref; OK(call(tn, 6, b.to())); OK(ref.ask(b, REF_STRING)); WORDS_ARE(words(ref, 6), L"<&"); OK(call(r, 6, b.to())); CHECK(!b.p); IS(get<int>(r, 8), 1); IS(get<int>(tn, 8), 3); WORDS_ARE(words(tn, 9), L"#text"); OK(call(r, 25, b.to())); OK(ref.ask(b, REF_STRING)); WORDS_ARE(words(ref, 6), L"a"); OK(call(r, 24, b.to())); CHECK(!b.p);
    OK(one(d, L"/a/b[2]", n)); WORDS_ARE(inner(n), L"two"); OK(one(d, L"/a/none", n)); CHECK(!n.p); CHECK(FAILED(one(d, L"/a[", n))); P ser; OK(one(d, L"/a/d", n)); OK(ser.ask(n, I_XML_SERIALIZER)); OK(call(ser, 8, (Text)T(L"in"))); WORDS_ARE(words(ser, 6), L"<d>in</d>");
    // A node outlives what the program had of its document, and goes into another.
    P other, od, on, copy; document(other); OK(od.ask(other, I_XML_DOCUMENT)); OK(call(od, 22, r.p, true, copy.to())); OK(on.ask(other, I_XML_NODE)); OK(call(on, 22, copy.p, x.to())); WORDS_ARE(xml(other), L"<a x=\"1\" z=\"4\"><b>one</b><b>two</b><!--c--><d>in</d>&lt;&amp;</a>");
    CHECK(FAILED(load(other, L"<a><b></a>")));
}
static void toast_of(const wchar_t *text, P &to) { P d, doc, f; document(d); OK(load(d, text)); OK(doc.ask(d, I_XML_DOCUMENT)); OK(factory(L"Windows.UI.Notifications.ToastNotification", I_TOAST_NEW, f)); OK(call(f, 6, doc.p, to.to())); }
static void test_toast() {
    P f, d, l, n; OK(factory(L"Windows.UI.Notifications.ToastNotificationManager", I_TOASTS, f)); OK(call(f, 8, 5, d.to())); OBJECT(d, L"Windows.Data.Xml.Dom.XmlDocument"); OK(call(d, 16, (Text)T(L"text"), l.to())); IS(get<UINT32>(l, 6), 2); IS(call(f, 8, 8, n.to()), E_INVALIDARG);
    // As the documentation's example does it.
    for (UINT32 k = 0; k < 2; k++) { P t, tn, x, e; OK(call(d, 11, (Text)T(k ? L"The second line \u00F6" : L"Title"), t.to())); OK(tn.ask(t, I_XML_NODE)); OK(call(l, 7, k, e.to())); OK(call(e, 22, tn.p, x.to())); }
    P top; OK(call(d, 8, top.to())); OK(call(top, 8, (Text)T(L"launch"), (Text)T(L"go here")));
    P make_, t, two, w, content; OK(factory(L"Windows.UI.Notifications.ToastNotification", I_TOAST_NEW, make_)); OK(call(make_, 6, d.p, t.to())); OBJECT(t, L"Windows.UI.Notifications.ToastNotification"); OK(call(t, 6, content.to())); CHECK(content.p == d.p); OK(two.ask(t, I_TOAST2)); OK(call(two, 6, (Text)T(L"tag"))); WORDS_ARE(words(two, 7), L"tag"); IS(call(make_, 6, (void *)NULL, n.to()), E_INVALIDARG);
    OK(call(f, 7, (Text)T(L"Mast.Test"), w.to())); OBJECT(w, L"Windows.UI.Notifications.ToastNotifier"); IS(get<int>(w, 8), 0);
    std::wstring arguments; Handler &clicked = kept_handler([&](void *, void *e) { P a; OK(a.ask(e, I_ACTIVATED)); arguments = words(a, 6); }); int reason = 9; Handler &gone = kept_handler([&](void *, void *e) { P a; OK(a.ask(e, I_DISMISSED)); reason = get<int>(a, 6); });
    INT64 a = 0, b = 0; OK(call(t, 11, &clicked, &a)); OK(call(t, 9, &gone, &b)); OK(call(w, 6, t.p)); CHECK(clicked.wait(1)); WORDS_ARE(arguments, L"go here"); IS(gone.calls, 0); OK(call(t, 12, a)); IS(clicked.count, 1);
    // Shown again and taken away; then one that another with its tag takes the place of.
    OK(call(w, 6, t.p)); OK(call(w, 7, t.p)); CHECK(gone.wait(1)); IS(reason, 1);
    P u, u2; toast_of(L"<toast><visual><binding template='ToastGeneric'><text>Alone</text></binding></visual><audio silent='true'/></toast>", u); OK(u2.ask(u, I_TOAST2)); OK(call(u2, 6, (Text)T(L"tag"))); OK(call(w, 6, t.p)); OK(call(w, 6, u.p)); CHECK(gone.wait(2)); OK(call(t, 10, b)); IS(gone.count, 1);
    P m, h; OK(m.ask(f, I_TOASTS2)); OK(call(m, 6, h.to())); OBJECT(h, L"Windows.UI.Notifications.ToastNotificationHistory"); OK(call(h, 11)); P five, user; OK(five.ask(f, I_TOASTS5)); OK(call(five, 6, user.to())); OBJECT(user, L"Windows.UI.Notifications.ToastNotificationManagerForUser"); OK(call(user, 6, n.to()));
    // Mast's thread rests now that there is nothing to tell. It once went round without an end, and took more memory each time.
    auto worked = [] { FILETIME x, k, u; GetProcessTimes(GetCurrentProcess(), &x, &x, &k, &u); return (((UINT64)k.dwHighDateTime << 32 | k.dwLowDateTime) + ((UINT64)u.dwHighDateTime << 32 | u.dwLowDateTime)) / 10000; };
    Sleep(300); UINT64 before = worked(); Sleep(500); UINT64 after = worked(); if (after - before > 200) { printf("  %u ms of work in 500 ms with nothing to do\n", (unsigned)(after - before)); failures++; }
}

static const Test tests[] = { { "xml", test_xml }, { "toast", test_toast } };
MAIN_RT(tests)
