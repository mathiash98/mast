// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What tests/msi/run.sh runs beside check.c: packages and cabinets that aren't as simple as those there, and what may never happen
// with them. It prints products.txt.

#include <windows.h>
#include <msi.h>
#include <msiquery.h>
#include <stdio.h>
#include <string.h>

static char here[300];
static const char *beside(const char *name) { static char path[4][400]; static int n; char *p = path[n++ & 3]; sprintf(p, "%s\\%s", here, name); return p; }
static int there(const char *path) { return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES; }
/* Every file below a folder, by its name. */
static void list(const char *folder) {
    char path[600];
    WIN32_FIND_DATAA d;
    sprintf(path, "%s\\*", folder);
    HANDLE h = FindFirstFileA(path, &d);
    if (h == INVALID_HANDLE_VALUE) { printf("  no %s\n", folder); return; }
    do {
        if (!strcmp(d.cFileName, ".") || !strcmp(d.cFileName, "..")) continue;
        sprintf(path, "%s\\%s", folder, d.cFileName);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) list(path); else printf("  %s\n", path);
    } while (FindNextFileA(h, &d));
    FindClose(h);
}

#define CODE(n) "{000100" n "-1111-4222-8333-444455556666}"
#define FOLDER "C:\\Program Files\\Small Product"
#define LINK "Small Product.lnk"
#define FOR_ALL "C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\" LINK
#define FOR_ONE "C:\\Users\\User\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs\\" LINK

static int once_more;
static int CALLBACK told(LPVOID context, UINT kind, LPCSTR text) {
    if (kind >> 24 == INSTALLMESSAGE_ERROR >> 24) printf("  told: %s\n", text);
    // While one changes the computer no other can, not even in the same thread.
    if (kind >> 24 == INSTALLMESSAGE_ACTIONSTART >> 24 && once_more && strstr(text, "InstallFinalize")) { once_more = 0; printf("  one inside of it: %u\n", MsiInstallProductA(beside("keeps.msi"), "")); }
    return kind >> 24 == INSTALLMESSAGE_ERROR >> 24 ? 0 : IDOK;
}
static void put(const char *path, const char *text) { DWORD n; HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); WriteFile(f, text, strlen(text), &n, 0); CloseHandle(f); }
static void first_line(const char *path) {
    char b[80] = "";
    DWORD n = 0;
    HANDLE f = CreateFileA(path, GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
    if (f != INVALID_HANDLE_VALUE) { ReadFile(f, b, 60, &n, 0); CloseHandle(f); }
    b[strcspn(b, "\r\n")] = 0;
    printf("  %s: '%s'\n", strrchr(path, '\\') + 1, b);
}
static unsigned install(const char *name, const char *line) { return MsiInstallProductA(beside(name), line); }
static unsigned away(const char *code) { return MsiConfigureProductA(code, 0, INSTALLSTATE_ABSENT); }
/* What of a product is outside of its files, and what the installer knows of it. */
static void state(const char *code) {
    char b[300], v[100] = "none";
    DWORD n = sizeof b, k = sizeof v;
    HKEY h;
    int key = !RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Small", 0, KEY_READ | KEY_WOW64_64KEY, &h);
    if (key) RegCloseKey(h);
    MsiGetProductInfoA(code, "VersionString", v, &k);
    int package = !MsiGetProductInfoA(code, "LocalPackage", b, &n) && there(b);
    char path[300];
    sprintf(path, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\%s", code);
    int uninstall = !RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ | KEY_WOW64_64KEY, &h);
    if (uninstall) RegCloseKey(h);
    printf("  state %d, version %s, package %d, uninstall key %d, its values %d, shortcuts %d %d\n", MsiQueryProductStateA(code), v, package, uninstall, key, there(FOR_ALL), there(FOR_ONE));
}

/* Names that lead out of the folder: no file gets out, and a package with one isn't installed. */
static void names(void) {
    HRESULT (WINAPI *extract)(const char *, const char *, DWORD, const char *, void *, DWORD) = (void *)GetProcAddress(LoadLibraryA("advpack.dll"), "ExtractFiles");
    CreateDirectoryA("C:\\outer", 0);
    CreateDirectoryA("C:\\outer\\inner", 0);
    printf("unpacked: %lx\n", extract(beside("names.cab"), "C:\\outer\\inner", 0, 0, 0, 0));
    list("C:\\outer");
    for (int i = 1; i <= 6; i++) {
        char name[20];
        sprintf(name, "names%d.msi", i);
        printf("%s: %u\n", name, MsiInstallProductA(beside(name), ""));
    }
    for (int i = 1; i <= 16; i++) {
        static const char *places[] = { "C:\\", "C:\\outer\\", "C:\\Program Files\\", "C:\\ProgramData\\", 0 }, *ends[] = { ".txt", ".lnk", ".ini", "", 0 };
        for (int p = 0; places[p]; p++) for (int e = 0; ends[e]; e++) {
            char path[100];
            sprintf(path, "%sup%d%s", places[p], i, ends[e]);
            if (there(path)) printf("  it got out: %s\n", path);
        }
    }
}

/* A folder that the person chose, or a setup for them: repairs and removals have to find it again. */
static void places(void) {
    printf("chosen folder: %u\n", install("place.msi", "INSTALLDIR=C:\\Games\\Here ALLUSERS=\"\""));
    list("C:\\Games");
    state(CODE("60"));
    DeleteFileA("C:\\Games\\Here\\hello.txt");
    printf("repaired: %u\n", MsiReinstallProductA(CODE("60"), REINSTALLMODE_FILEOLDERVERSION | REINSTALLMODE_MACHINEDATA | REINSTALLMODE_SHORTCUT));
    list("C:\\Games");
    list(FOLDER);
    printf("removed: %u\n", away(CODE("60")));
    list("C:\\Games");
    state(CODE("60"));
    // As a Mast before this one left it.
    printf("again: %u\n", install("place.msi", "INSTALLDIR=C:\\Games\\There"));
    RegDeleteKeyExA(HKEY_LOCAL_MACHINE, "Software\\Mast\\Installer\\Products\\" CODE("60") "\\Folders", KEY_WOW64_64KEY, 0);
    printf("removed: %u\n", away(CODE("60")));
    list("C:\\Games");
}
/* A newer product in an older one's place. */
static void upgrades(void) {
    printf("older: %u\n", install("late1.msi", ""));
    printf("newer, the older one goes at the end: %u\n", install("late2.msi", ""));
    state(CODE("61"));
    state(CODE("62"));
    list(FOLDER);
    char b[40];
    GetPrivateProfileStringA("one", "version", "none", b, sizeof b, FOLDER "\\small.ini");
    printf("  ini %s\n", b);
    printf("removed: %u\n", away(CODE("62")));
    state(CODE("62"));
    list(FOLDER);
    DeleteFileA(FOLDER "\\sub\\odd.bin");

    printf("older: %u\n", install("early1.msi", "GREETING=old"));
    list(FOLDER);
    printf("newer, the older one goes first, and then it fails: %u\n", install("early2.msi", ""));
    state(CODE("63"));
    state(CODE("64"));
    list(FOLDER);
    char code[40] = "";
    MsiEnumRelatedProductsA("{00021063-1111-4222-8333-444455556666}", 0, 0, code);
    printf("  related: %s\n", code);
    printf("newer: %u\n", install("early3.msi", ""));
    state(CODE("63"));
    state(CODE("64"));
    list(FOLDER);
    printf("removed: %u\n", away(CODE("64")));
    list(FOLDER);

    printf("one product: %u\n", install("minor1.msi", ""));
    printf("its next package: %u, with a word: %u\n", install("minor2.msi", ""), install("minor2.msi", "REINSTALL=ALL REINSTALLMODE=vomus"));
    state(CODE("65"));
    char path[300], version[40] = "";
    DWORD n = sizeof path;
    MsiGetProductInfoA(CODE("65"), "LocalPackage", path, &n);
    MSIHANDLE db, view, row;
    if (!MsiOpenDatabaseA(path, MSIDBOPEN_READONLY, &db)) {
        n = sizeof version;
        if (!MsiDatabaseOpenViewA(db, "SELECT `Value` FROM `Property` WHERE `Property` = 'ProductVersion'", &view) && !MsiViewExecute(view, 0) && !MsiViewFetch(view, &row)) { MsiRecordGetStringA(row, 1, version, &n); MsiCloseHandle(row); }
        MsiCloseHandle(view);
        MsiCloseHandle(db);
    }
    printf("  the package that is kept: %s\n", version);
    printf("removed: %u\n", away(CODE("65")));
}
/* What components say of themselves. */
static void components(void) {
    CreateDirectoryA(FOLDER, 0);
    put(FOLDER "\\hello.txt", "mine\r\n");
    printf("one that never writes over a file: %u\n", install("keeps.msi", ""));
    first_line(FOLDER "\\hello.txt");
    list(FOLDER);
    printf("repaired: %u\n", MsiReinstallProductA(CODE("67"), REINSTALLMODE_FILEREPLACE));
    first_line(FOLDER "\\hello.txt");
    printf("removed: %u\n", away(CODE("67")));
    list(FOLDER);

    printf("conditions: %u\n", install("again.msi", ""));
    DeleteFileA(FOLDER "\\hello.txt");
    printf("repaired without them: %u\n", MsiConfigureProductExA(CODE("6B"), 0, INSTALLSTATE_DEFAULT, "REINSTALL=ALL GONE=1"));
    list(FOLDER);
    printf("removed: %u\n", away(CODE("6B")));
    list(FOLDER);
}
static unsigned sum_of(const char *path) {
    static unsigned char b[300000];
    DWORD n = 0;
    unsigned sum = 0;
    HANDLE f = CreateFileA(path, GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return 0;
    ReadFile(f, b, sizeof b, &n, 0);
    CloseHandle(f);
    for (DWORD i = 0; i < n; i++) sum = sum * 31 + b[i];
    return sum;
}
static void cabinets(void) {
    static const char *names[] = { "split1.msi", "split2.msi", "split3.msi" }, *codes[] = { CODE("68"), CODE("69"), CODE("6C") };
    for (int i = 0; i < 3; i++) {
        printf("a file in three cabinets: %u\n", install(names[i], "ADDLOCAL=ALL"));
        printf("  %08x %08x %08x %08x\n", sum_of(FOLDER "\\hello.txt"), sum_of(FOLDER "\\A longer name.txt"), sum_of(FOLDER "\\sub\\odd.bin"), sum_of(FOLDER "\\extra.txt"));
        printf("removed: %u\n", away(codes[i]));
    }
    printf("a cabinet that goes on in itself: %u\n", install("ring.msi", "ADDLOCAL=ALL"));
    printf("one that began in itself: %u\n", install("back.msi", "ADDLOCAL=ALL"));
}
static void others(void) {
    printf("a restart in the middle: %u\n", install("force.msi", ""));
    state(CODE("6A"));
    printf("removed: %u\n", away(CODE("6A")));
    printf("no restart, please: %u\n", install("force.msi", "REBOOT=ReallySuppress"));
    state(CODE("6A"));
    printf("removed: %u, with a restart: %u\n", away(CODE("6A")), install("place.msi", "REBOOT=Force"));
    away(CODE("60"));
    printf("a transform that isn't there: %u\n", install("place.msi", "TRANSFORMS=none.mst"));
    MSIHANDLE p;
    char b[60] = "";
    DWORD n = sizeof b;
    if (!MsiOpenPackageExA(beside("place.msi"), 0, &p)) { MsiGetPropertyA(p, "MsiNetAssemblySupport", b, &n); MsiCloseHandle(p); }
    printf("assemblies of .NET: %s\n", b);
}
/* The values below a key of HKEY_CLASSES_ROOT. */
static void keys(const char *path) {
    HKEY h;
    char name[200], text[300], next[400];
    if (RegOpenKeyExA(HKEY_CLASSES_ROOT, path, 0, KEY_READ | KEY_WOW64_64KEY, &h)) { printf("  %s: none\n", path); return; }
    DWORD n = sizeof name, m = sizeof text, i;
    for (i = 0; !RegEnumValueA(h, i, name, &n, 0, 0, (BYTE *)text, &m); i++, n = sizeof name, m = sizeof text) {
        // The installer's folder has a name of its own choice.
        char *icon = strstr(text, "small.ico");
        printf("  %s: %s = %s\n", path, name, icon ? icon : text);
    }
    for (i = 0, n = sizeof name; !RegEnumKeyExA(h, i, name, &n, 0, 0, 0, 0); i++, n = sizeof name) { sprintf(next, "%s\\%s", path, name); keys(next); }
    RegCloseKey(h);
}
/* A question with more conditions than there are bits in a word, and a table that goes while a view has it. */
static void questions(void) {
    static char q[6000];
    char w[60] = "";
    DWORD n = sizeof w;
    MSIHANDLE db, view, row, drop;
    if (MsiOpenDatabaseA(beside("place.msi"), MSIDBOPEN_TRANSACT, &db)) return;
    strcpy(q, "SELECT `Value` FROM `Property` WHERE `Property` = 'ProductName'");
    for (int i = 0; i < 100; i++) sprintf(q + strlen(q), " AND `Value` <> 'no %d'", i);
    unsigned e = MsiDatabaseOpenViewA(db, q, &view), f = MsiViewExecute(view, 0), g = MsiViewFetch(view, &row);
    if (!g) { MsiRecordGetStringA(row, 1, w, &n); MsiCloseHandle(row); }
    printf("a hundred conditions: %u %u %u '%s'\n", e, f, g, w);
    MsiCloseHandle(view);
    MsiDatabaseOpenViewA(db, "SELECT `Property` FROM `Property`", &view);
    MsiViewExecute(view, 0);
    MsiDatabaseOpenViewA(db, "DROP TABLE `Property`", &drop);
    e = MsiViewExecute(drop, 0);
    MsiCloseHandle(drop);
    for (int i = 0; i < 200; i++) { MSIHANDLE r = MsiCreateRecord(20); MsiCloseHandle(r); }
    n = sizeof w;
    g = MsiViewFetch(view, &row);
    if (!g) { MsiRecordGetStringA(row, 1, w, &n); MsiCloseHandle(row); }
    printf("a table that went: %u, a row of it: %u '%s'\n", e, g, w);
    MsiCloseHandle(view);
    MsiCloseHandle(db);
}
static void shown(void) {
    static const char *all[] = { "CLSID\\{0000C001-1111-4222-8333-444455556666}", "AppID\\{0000A001-1111-4222-8333-444455556666}", "FileType\\{0000C001-1111-4222-8333-444455556666}",
        "Small.Thing.1", "Small.Thing", "Small.File", ".smallfile", "MIME\\Database\\Content Type\\small/file" };
    printf("shown to others: %u\n", install("shown.msi", ""));
    for (int i = 0; i < 8; i++) keys(all[i]);
    printf("removed: %u\n", away(CODE("6D")));
    for (int i = 0; i < 8; i++) keys(all[i]);
}
/* One installation at a time: Global\_MSIExecute. A process that dies with it gives it back. */
static void turns(const char *self) {
    char line[400];
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    HANDLE ready = CreateEventA(0, TRUE, FALSE, "products.ready");
    sprintf(line, "\"%s\" hold", self);
    if (!CreateProcessA(0, line, 0, 0, FALSE, 0, 0, 0, &si, &pi)) return;
    printf("another one has its turn: %lu\n", WaitForSingleObject(ready, 20000));
    printf("  so this one: %u\n", install("place.msi", ""));
    TerminateProcess(pi.hProcess, 1);
    WaitForSingleObject(pi.hProcess, 20000);
    once_more = 1;
    printf("it died: %u\n", install("place.msi", ""));
    HANDLE m = CreateMutexA(0, FALSE, "Global\\_MSIExecute");
    printf("free after it: %d\n", WaitForSingleObject(m, 0) == WAIT_OBJECT_0);
    ReleaseMutex(m);
    CloseHandle(m);
    printf("removed: %u\n", away(CODE("60")));
}

int main(int argc, char **argv) {
    char self[300];
    GetModuleFileNameA(0, self, sizeof self);
    if (argc > 1) {
        HANDLE m = CreateMutexA(0, FALSE, "Global\\_MSIExecute");
        WaitForSingleObject(m, INFINITE);
        SetEvent(OpenEventA(EVENT_MODIFY_STATE, FALSE, "products.ready"));
        Sleep(60000);
        return 0;
    }
    GetModuleFileNameA(0, here, sizeof here);
    *strrchr(here, '\\') = 0;
    setvbuf(stdout, 0, _IONBF, 0);
    MsiSetInternalUI(INSTALLUILEVEL_NONE, 0);
    MsiSetExternalUIA(told, INSTALLLOGMODE_ERROR | INSTALLLOGMODE_ACTIONSTART, 0);
    names();
    places();
    upgrades();
    components();
    cabinets();
    others();
    shown();
    questions();
    turns(self);
    return 0;
}
