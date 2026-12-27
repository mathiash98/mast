// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/system/controls.cpp: the controls of user32 and comctl32 as programs use them by messages, in windows that are never shown.
// With `speed` as its argument it only says how long some of it takes.
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>

static int failures, checks;
#define CHECK(x) do { checks++; SetLastError(0); if (!(x)) { printf("  line %d: %s (%lu)\n", __LINE__, #x, GetLastError()); failures++; } } while (0)
#define IS(x, v) do { checks++; long long r_ = (long long)(x), v_ = (long long)(v); if (r_ != v_) { printf("  line %d: %s is %lld, not %lld\n", __LINE__, #x, r_, v_); failures++; } } while (0)

// What the parent was told, by code, and what it does about it.
static HWND parent, tree, list_view;
static int edits, selections, deleted, all_deleted, tips_a, tips_w, asked, expanding, tree_deleted, list_deleted, changing;
static bool rebuild;
static HWND label;
static HTREEITEM fresh;
static HTREEITEM branch(const char *text, HTREEITEM in) {
    TVINSERTSTRUCTA i = {};
    i.hParent = in; i.hInsertAfter = TVI_LAST; i.item.mask = TVIF_TEXT | TVIF_PARAM; i.item.pszText = (char *)text; i.item.lParam = 7;
    return (HTREEITEM)SendMessageA(tree, TVM_INSERTITEMA, 0, (LPARAM)&i);
}
static LRESULT notified(NMHDR *n) {
    switch (n->code) {
    case TTN_GETDISPINFOA: { NMTTDISPINFOA *t = (NMTTDISPINFOA *)n; tips_a++; strcpy(t->szText, "an \xE9 tip"); t->uFlags |= TTF_DI_SETITEM; break; }
    case TTN_GETDISPINFOW: tips_w++; break;
    case NM_DBLCLK: if (rebuild) { TreeView_DeleteAllItems(tree); fresh = branch("new", TVI_ROOT); branch("child", fresh); } break;
    case TVN_ITEMEXPANDINGA: case TVN_ITEMEXPANDINGW: expanding++; break;
    case TVN_DELETEITEMA: case TVN_DELETEITEMW: if (((NMTREEVIEWA *)n)->itemOld.lParam == 7) tree_deleted++; break;
    case LVN_DELETEITEM: list_deleted++; break;
    case LVN_ITEMCHANGED: changing++; break;
    case LVN_GETDISPINFOA: asked++; ((NMLVDISPINFOA *)n)->item.pszText = (char *)"text"; break;
    // The edit is there already, and a program may limit it, change its text or refuse it.
    case LVN_BEGINLABELEDITA: label = ListView_GetEditControl(list_view); SendMessageA(label, EM_SETLIMITTEXT, 5, 0); return ((NMLVDISPINFOA *)n)->item.iItem == 1;
    case TVN_BEGINLABELEDITA: label = TreeView_GetEditControl(tree); SetWindowTextA(label, "mine"); return 0;
    }
    return 0;
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND && (HIWORD(w) == CBN_EDITCHANGE || HIWORD(w) == CBN_EDITUPDATE)) edits++;
    if (m == WM_COMMAND && HIWORD(w) == CBN_SELCHANGE) selections++;
    if (m == WM_DELETEITEM) { deleted++; all_deleted += (int)((DELETEITEMSTRUCT *)l)->itemData; }
    if (m == WM_MEASUREITEM) { ((MEASUREITEMSTRUCT *)l)->itemHeight = 12; return TRUE; }
    if (m == WM_NOTIFY) return notified((NMHDR *)l);
    return DefWindowProcA(h, m, w, l);
}
static HWND make(const char *name, DWORD style, int id = 9, int width = 300, int height = 200) {
    HWND h = CreateWindowA(name, "", WS_CHILD | style, 0, 0, width, height, parent, (HMENU)(INT_PTR)id, NULL, NULL);
    if (!h) { printf("  no %s: %lu\n", name, GetLastError()); failures++; }
    return h;
}

static void status_bar() {
    HWND s = make(STATUSCLASSNAMEA, WS_VISIBLE);
    // Whatever the program has for a part that it draws itself is the program's.
    for (int i = 0; i < 3; i++) IS(SendMessageA(s, SB_SETTEXTA, 0 | SBT_OWNERDRAW, 0x12345678), TRUE);
    IS(SendMessageA(s, SB_SETTEXTA, 0, (LPARAM)"text"), TRUE);
    char text[32] = "";
    SendMessageA(s, SB_GETTEXTA, 0, (LPARAM)text);
    CHECK(!strcmp(text, "text"));
    SendMessageA(s, SB_SETTEXTA, 0 | SBT_OWNERDRAW, 0x12345678);
    CHECK(DestroyWindow(s));
}
static LRESULT CALLBACK passes_on(HWND h, UINT m, WPARAM w, LPARAM l) { return CallWindowProcA((WNDPROC)GetWindowLongPtrA(h, GWLP_USERDATA), h, m, w, l); }
static void edit() {
    HWND e = make("EDIT", ES_MULTILINE | ES_AUTOVSCROLL);
    SetWindowTextA(e, "hello \xE9t\xE9\r\nsecond");
    for (int subclassed = 0; subclassed < 2; subclassed++) {
        char line[32];
        memset(line, '#', sizeof line);
        *(WORD *)line = 11;
        IS(SendMessageA(e, EM_GETLINE, 0, (LPARAM)line), 9);
        CHECK(!memcmp(line, "hello \xE9t\xE9##", 11));
        memset(line, '#', sizeof line);
        *(WORD *)line = 4;
        IS(SendMessageA(e, EM_GETLINE, 1, (LPARAM)line), 4);
        CHECK(!memcmp(line, "seco##", 6));
        WCHAR wide[16] = {};
        *(WORD *)wide = 3;
        IS(SendMessageW(e, EM_GETLINE, 1, (LPARAM)wide), 3);
        CHECK(!memcmp(wide, L"sec", 8));
        // The same through a procedure of the program's.
        if (subclassed) break;
        SetWindowLongPtrA(e, GWLP_USERDATA, GetWindowLongPtrA(e, GWLP_WNDPROC));
        SetWindowLongPtrA(e, GWLP_WNDPROC, (LONG_PTR)passes_on);
    }
    DestroyWindow(e);

    // Lines made from the change on are those that the whole text would have.
    for (int wraps = 0; wraps < 2; wraps++) {
        HWND a = make("EDIT", ES_MULTILINE | ES_AUTOVSCROLL | (wraps ? 0 : ES_AUTOHSCROLL | WS_HSCROLL), 9, 120, 200), b = make("EDIT", ES_MULTILINE | ES_AUTOVSCROLL | (wraps ? 0 : ES_AUTOHSCROLL | WS_HSCROLL), 9, 120, 200);
        static const char *const pieces[] = { "one two three four five six seven", "\r\n", "x", "\r", "\n", "", " and more words to wrap around", "\n", "\r\n\r\n", "end" };
        unsigned r = 5;
        int bad = 0;
        for (int i = 0; i < 400; i++) {
            r = r * 1103515245 + 12345;
            int n = GetWindowTextLengthA(a), from = r / 65536 % (n + 1), to = from + r / 7 % 9;
            if (i % 3 == 0) from = to = n;
            SendMessageA(a, EM_SETSEL, from, to > n ? n : to);
            SendMessageA(a, EM_REPLACESEL, i % 2, (LPARAM)pieces[r / 1024 % 10]);
            if (i % 17 == 0) SendMessageA(a, EM_UNDO, 0, 0);
            static char text[40000];
            GetWindowTextA(a, text, sizeof text);
            SetWindowTextA(b, text);
            int lines = (int)SendMessageA(a, EM_GETLINECOUNT, 0, 0);
            if (lines != SendMessageA(b, EM_GETLINECOUNT, 0, 0)) bad++;
            for (int k = 0; k < lines; k++) if (SendMessageA(a, EM_LINEINDEX, k, 0) != SendMessageA(b, EM_LINEINDEX, k, 0) || SendMessageA(a, EM_LINELENGTH, SendMessageA(a, EM_LINEINDEX, k, 0), 0) != SendMessageA(b, EM_LINELENGTH, SendMessageA(b, EM_LINEINDEX, k, 0), 0)) { bad++; break; }
        }
        IS(bad, 0);
        DestroyWindow(a); DestroyWindow(b);
    }
    // What a change replaced comes back, and goes again.
    e = make("EDIT", ES_MULTILINE | ES_AUTOVSCROLL);
    char text[64];
    SetWindowTextA(e, "one two three");
    IS(SendMessageA(e, EM_CANUNDO, 0, 0), 0);
    SendMessageA(e, EM_SETSEL, 4, 7);
    SendMessageA(e, EM_REPLACESEL, TRUE, (LPARAM)"2");
    IS(SendMessageA(e, EM_CANUNDO, 0, 0), 1);
    SendMessageA(e, EM_UNDO, 0, 0); GetWindowTextA(e, text, 64); CHECK(!strcmp(text, "one two three"));
    SendMessageA(e, EM_UNDO, 0, 0); GetWindowTextA(e, text, 64); CHECK(!strcmp(text, "one 2 three"));
    // Typing is one change.
    SendMessageA(e, EM_SETSEL, 11, 11);
    for (const char *k = " four"; *k; k++) SendMessageA(e, WM_CHAR, *k, 0);
    SendMessageA(e, EM_UNDO, 0, 0); GetWindowTextA(e, text, 64); CHECK(!strcmp(text, "one 2 three"));
    SendMessageA(e, EM_UNDO, 0, 0); GetWindowTextA(e, text, 64); CHECK(!strcmp(text, "one 2 three four"));
    for (int i = 0; i < 6; i++) SendMessageA(e, WM_CHAR, 8, 0);
    GetWindowTextA(e, text, 64); CHECK(!strcmp(text, "one 2 thre"));
    SendMessageA(e, EM_UNDO, 0, 0); GetWindowTextA(e, text, 64); CHECK(!strcmp(text, "one 2 three four"));
    DestroyWindow(e);
}
static void combo() {
    HWND before = make("BUTTON", WS_TABSTOP | WS_VISIBLE | WS_GROUP, 11), c = make("COMBOBOX", CBS_DROPDOWN | WS_TABSTOP | WS_VISIBLE, 12), after = make("BUTTON", WS_TABSTOP | WS_VISIBLE, 13);
    HWND inner = GetWindow(c, GW_CHILD);
    CHECK(inner != NULL);
    CHECK(GetNextDlgTabItem(parent, inner, FALSE) == after);
    CHECK(GetNextDlgTabItem(parent, inner, TRUE) == before);
    CHECK(GetNextDlgGroupItem(parent, inner, FALSE) == after);
    CHECK(GetNextDlgGroupItem(parent, inner, TRUE) == before);
    SendMessageA(c, CB_ADDSTRING, 0, (LPARAM)"first");
    SendMessageA(c, CB_ADDSTRING, 0, (LPARAM)"second");
    edits = selections = 0;
    SendMessageA(c, CB_SETCURSEL, 1, 0);
    char text[32] = "";
    GetWindowTextA(c, text, sizeof text);
    CHECK(!strcmp(text, "second"));
    SendMessageA(c, CB_SELECTSTRING, -1, (LPARAM)"fir");
    SetWindowTextA(c, "other");
    SendMessageA(c, CB_SETCURSEL, -1, 0);
    IS(edits, 0); IS(selections, 0);
    // What a person types is told of.
    SendMessageA(inner, WM_CHAR, 'x', 0);
    IS(edits, 2);
    DestroyWindow(before); DestroyWindow(c); DestroyWindow(after);
    // The items' data comes back when the control goes.
    HWND l = make("LISTBOX", LBS_OWNERDRAWFIXED);
    c = make("COMBOBOX", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED);
    for (int i = 1; i <= 3; i++) { SendMessageA(l, LB_ADDSTRING, 0, i); SendMessageA(c, CB_ADDSTRING, 0, 10 * i); }
    deleted = all_deleted = 0;
    DestroyWindow(l);
    IS(deleted, 3); IS(all_deleted, 6);
    DestroyWindow(c);
    IS(deleted, 6); IS(all_deleted, 66);
}
static int row(int i, const char *text, const char *second = NULL) {
    LVITEMA it = {};
    it.mask = LVIF_TEXT; it.iItem = i; it.pszText = (char *)text;
    int at = (int)SendMessageA(list_view, LVM_INSERTITEMA, 0, (LPARAM)&it);
    if (second) for (int k = 1; k < 3; k++) { char t[32]; snprintf(t, sizeof t, "%s %d", second, k); it.iItem = at; it.iSubItem = k; it.pszText = t; SendMessageA(list_view, LVM_SETITEMTEXTA, at, (LPARAM)&it); }
    return at;
}
static void lists() {
    list_view = make(WC_LISTVIEWA, LVS_REPORT | LVS_SINGLESEL | LVS_EDITLABELS);
    LVCOLUMNA co = {};
    for (int i = 0; i < 3; i++) { co.mask = LVCF_WIDTH | LVCF_SUBITEM | LVCF_TEXT; co.cx = 60; co.iSubItem = i; co.pszText = (char *)"c"; SendMessageA(list_view, LVM_INSERTCOLUMNA, i, (LPARAM)&co); }
    for (int i = 0; i < 3; i++) row(i, "row", "a longer text");
    ListView_SetItemState(list_view, 0, LVIS_SELECTED, LVIS_SELECTED);
    changing = 0;
    ListView_SetItemState(list_view, 2, LVIS_SELECTED, LVIS_SELECTED);
    IS(ListView_GetSelectedCount(list_view), 1);
    IS(ListView_GetNextItem(list_view, -1, LVNI_SELECTED), 2);
    IS(changing, 2);    // the one that was, and the one that is
    // The columns behind one that goes keep their texts.
    ListView_DeleteColumn(list_view, 1);
    co.mask = LVCF_SUBITEM;
    CHECK(SendMessageA(list_view, LVM_GETCOLUMNA, 1, (LPARAM)&co));
    IS(co.iSubItem, 1);
    char text[32] = "";
    LVITEMA it = {}; it.iSubItem = 1; it.pszText = text; it.cchTextMax = sizeof text;
    SendMessageA(list_view, LVM_GETITEMTEXTA, 0, (LPARAM)&it);
    CHECK(!strcmp(text, "a longer text 2"));
    ListView_SetColumnWidth(list_view, 1, LVSCW_AUTOSIZE);
    CHECK(ListView_GetColumnWidth(list_view, 1) > 40);
    // The edit of a label is there as the parent is asked.
    label = NULL;
    HWND e = (HWND)SendMessageA(list_view, LVM_EDITLABELA, 0, 0);
    CHECK(e != NULL && label == e);
    IS(SendMessageA(e, EM_GETLIMITTEXT, 0, 0), 5);
    SendMessageA(list_view, LVM_CANCELEDITLABEL, 0, 0);
    label = NULL;
    CHECK(SendMessageA(list_view, LVM_EDITLABELA, 1, 0) == 0);
    CHECK(label != NULL && !IsWindow(label));
    CHECK(ListView_GetEditControl(list_view) == NULL);
    list_deleted = 0;
    DestroyWindow(list_view);
    IS(list_deleted, 3);

    // The width of the columns is found once, not again for each item, and anew when a text changes.
    list_view = make(WC_LISTVIEWA, LVS_LIST);
    for (int i = 0; i < 300; i++) row(i, LPSTR_TEXTCALLBACKA);
    asked = 0;
    RECT r;
    for (int i = 0; i < 10; i++) { r.left = LVIR_BOUNDS; SendMessageA(list_view, LVM_GETITEMRECT, i, (LPARAM)&r); }
    CHECK(asked <= 450);
    // An item in a later column stands farther across when the columns are wider.
    auto across = []() { RECT r; r.left = LVIR_BOUNDS; SendMessageA(list_view, LVM_GETITEMRECT, 100, (LPARAM)&r); return r.left; };
    LONG first = across();
    CHECK(first > 0);
    ListView_SetItemText(list_view, 3, 0, (char *)"a text that is much longer than the others are");
    CHECK(across() > first);
    ListView_DeleteItem(list_view, 3);
    IS(across(), first);
    DestroyWindow(list_view);
}
static void trees() {
    tree = make(WC_TREEVIEWA, TVS_HASBUTTONS | TVS_LINESATROOT | TVS_HASLINES | TVS_EDITLABELS);
    HTREEITEM a = branch("old", TVI_ROOT);
    branch("child", a);
    branch("last", TVI_ROOT);
    // The program makes the tree anew as it hears of the double click.
    RECT r;
    memcpy(&r, &a, sizeof a);
    CHECK(SendMessageA(tree, TVM_GETITEMRECT, TRUE, (LPARAM)&r));
    rebuild = true; expanding = 0;
    SendMessageA(tree, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(r.left + 3, r.top + 3));
    rebuild = false;
    IS(expanding, 0);
    IS(TreeView_GetCount(tree), 2);
    label = NULL;
    HWND e = (HWND)SendMessageA(tree, TVM_EDITLABELA, 0, (LPARAM)fresh);
    CHECK(e != NULL && label == e);
    char text[32] = "";
    if (e) GetWindowTextA(e, text, sizeof text);
    CHECK(!strcmp(text, "mine"));
    SendMessageA(tree, TVM_ENDEDITLABELNOW, TRUE, 0);
    tree_deleted = 0;
    DestroyWindow(tree);
    IS(tree_deleted, 2);
}
static void tips() {
    HWND t = CreateWindowA(TOOLTIPS_CLASSA, "", WS_POPUP, 0, 0, 0, 0, parent, NULL, NULL, NULL);
    TTTOOLINFOA i = {};
    i.cbSize = sizeof i; i.hwnd = parent; i.uId = 5; i.rect.right = i.rect.bottom = 50; i.lpszText = LPSTR_TEXTCALLBACKA;
    CHECK(SendMessageA(t, TTM_ADDTOOLA, 0, (LPARAM)&i));
    tips_a = tips_w = 0;
    for (int n = 0; n < 2; n++) {
        char text[100] = "";
        i.lpszText = text;
        SendMessageA(t, TTM_GETTEXTA, sizeof text, (LPARAM)&i);
        CHECK(!strcmp(text, "an \xE9 tip"));
    }
    // An ANSI parent is asked in ANSI, and once, as it said that its answer is to be kept.
    IS(tips_a, 1); IS(tips_w, 0);
    DestroyWindow(t);
}
static void templates() {
    // The old form of a template, whose first control has creation data of 2, 4, 6 and 8 bytes with their count's.
    for (WORD size = 0; size <= 8; size += 2) {
        WORD t[128] = {}, *p = t;
        *(DWORD *)p = WS_POPUP; p += 4; *p++ = 3; p += 4;     // three controls at 0, 0, without size
        *p++ = 0; *p++ = 0; *p++ = 0;                           // no menu, the usual class, no title
        for (int i = 0; i < 3; i++) {
            if ((p - t) & 1) p++;
            *(DWORD *)p = WS_CHILD; p += 4; p += 4; *p++ = (WORD)(20 + i);
            *p++ = 0xFFFF; *p++ = 0x82; *p++ = 0;
            WORD extra = i == 0 ? size : 0;
            *p++ = extra;
            if (extra > 2) { memset(p, 0x41, extra - 2); p += (extra - 2) / 2; }
        }
        HWND d = CreateDialogIndirectA(NULL, (DLGTEMPLATE *)t, NULL, NULL);
        CHECK(d != NULL && GetDlgItem(d, 20) && GetDlgItem(d, 21) && GetDlgItem(d, 22));
        if (d) DestroyWindow(d);
    }
}
static void bars() {
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP b = CreateBitmap(20, 20, 1, 32, NULL);
    HGDIOBJ old = SelectObject(dc, b);
    for (int size = 0; size < 6; size++) for (int upright = 0; upright < 2; upright++) {
        HWND p = make(PROGRESS_CLASSA, PBS_MARQUEE | (upright ? PBS_VERTICAL : 0), 9, upright ? 20 : size, upright ? size : 20);
        SendMessageA(p, PBM_SETMARQUEE, TRUE, 0);
        SendMessageA(p, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT);
        CHECK(DestroyWindow(p));
    }
    SelectObject(dc, old); DeleteObject(b); DeleteDC(dc);
}
static void big_texts() {
    // The room of a big buffer comes back after each call.
    HWND e = make("EDIT", 0);
    SetWindowTextA(e, "small");
    char *text = (char *)malloc(300000);
    MEMORYSTATUSEX before = { sizeof before }, after = { sizeof after };
    int bad = 0;
    for (int i = 0; i < 300; i++) {
        if (i == 20) GlobalMemoryStatusEx(&before);
        if (GetWindowTextA(e, text, 300000) != 5) bad++;
    }
    GlobalMemoryStatusEx(&after);
    IS(bad, 0);
    CHECK(after.ullAvailVirtual + (32 << 20) > before.ullAvailVirtual);
    free(text);
    DestroyWindow(e);
}

static double now() { LARGE_INTEGER a, f; QueryPerformanceCounter(&a); QueryPerformanceFrequency(&f); return 1000.0 * a.QuadPart / f.QuadPart; }
static void speed() {
    for (int kind = 0; kind < 2; kind++) for (int n = 1000; n <= 4000; n *= 2) {
        double best = 1e9;
        for (int k = 0; k < 3; k++) {
            HWND e = make("EDIT", WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | (kind ? ES_AUTOHSCROLL | WS_HSCROLL : 0), 9, 500, 300);
            SendMessageA(e, EM_SETLIMITTEXT, 0, 0);
            double t = now();
            for (int i = 0; i < n; i++) { SendMessageA(e, EM_SETSEL, 0x7FFFFFF, 0x7FFFFFF); SendMessageA(e, EM_REPLACESEL, k == 2, (LPARAM)"2026-12-26 12:00:00 a line of a log as programs write it\r\n"); }
            t = now() - t;
            if (t < best) best = t;
            DestroyWindow(e);
        }
        printf("%d lines added to an edit %s: %.0f ms\n", n, kind ? "that scrolls across" : "that wraps", best);
    }
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP b = CreateBitmap(500, 300, 1, 32, NULL);
    HGDIOBJ old = SelectObject(dc, b);
    static const DWORD views[] = { LVS_SMALLICON, LVS_LIST };
    for (int v = 0; v < 2; v++) {
        list_view = make(WC_LISTVIEWA, views[v], 9, 500, 300);
        for (int i = 0; i < 4000; i++) row(i, "an item of the list");
        double best = 1e9;
        for (int k = 0; k < 5; k++) { double t = now(); SendMessageA(list_view, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT); t = now() - t; if (t < best) best = t; }
        printf("4000 items %s painted: %.2f ms\n", v ? "in a list" : "with small icons", best);
        DestroyWindow(list_view);
    }
    SelectObject(dc, old); DeleteObject(b); DeleteDC(dc);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    INITCOMMONCONTROLSEX all = { sizeof all, 0xFFFF };
    InitCommonControlsEx(&all);
    WNDCLASSA c = {};
    c.lpfnWndProc = proc; c.lpszClassName = "MastControls";
    RegisterClassA(&c);
    parent = CreateWindowA("MastControls", "", WS_OVERLAPPEDWINDOW, 0, 0, 600, 400, NULL, NULL, NULL, NULL);
    if (argc > 1 && !strcmp(argv[1], "speed")) { speed(); return 0; }
    static const struct { const char *name; void (*run)(); } parts[] = { { "templates", templates }, { "bars", bars }, { "edit", edit }, { "combo", combo }, { "lists", lists }, { "tips", tips }, { "big_texts", big_texts }, { "trees", trees }, { "status_bar", status_bar } };
    for (auto &p : parts) if (argc < 2 || !strcmp(argv[1], p.name)) p.run();
    DestroyWindow(parent);
    printf("controls: done, %d failed of %d\n", failures, checks);
    return failures != 0;
}
