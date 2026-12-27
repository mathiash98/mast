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

static int CALLBACK told(LPVOID context, UINT kind, LPCSTR text) {
    if (kind >> 24 == INSTALLMESSAGE_ERROR >> 24) printf("  told: %s\n", text);
    return kind >> 24 == INSTALLMESSAGE_ERROR >> 24 ? 0 : IDOK;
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

int main(void) {
    GetModuleFileNameA(0, here, sizeof here);
    *strrchr(here, '\\') = 0;
    setvbuf(stdout, 0, _IONBF, 0);
    MsiSetInternalUI(INSTALLUILEVEL_NONE, 0);
    MsiSetExternalUIA(told, INSTALLLOGMODE_ERROR, 0);
    names();
    return 0;
}
