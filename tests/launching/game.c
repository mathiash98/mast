// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/launching/game.c: a program that stands for a game, an installer or a launcher. It writes the arguments it got beside itself.
#define COBJMACROS
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
// What games import, though this one doesn't call it.
__declspec(dllimport) HRESULT WINAPI DirectInput8Create(HINSTANCE, DWORD, REFIID, void **, IUnknown *);
void *volatile used = DirectInput8Create;
int WINAPI WinMain(HINSTANCE me, HINSTANCE x, LPSTR line, int show) {
    char at[MAX_PATH];
    GetModuleFileNameA(NULL, at, sizeof at);
    strcat(at, ".log");
    FILE *f = fopen(at, "a");
    if (f) { fprintf(f, "[%s]\n", line); fclose(f); }
    if (!strcmp(line, "where")) {
        GetCurrentDirectoryA(sizeof at, at);
        f = fopen("C:\\Users\\Public\\where.txt", "w");
        if (f) { fputs(at, f); fclose(f); }
    }
    // As an installer does for a game whose data isn't beside the program.
    if (strstr(line, "/shortcut")) {
        WCHAR self[MAX_PATH];
        IShellLinkW *link = NULL; IPersistFile *file = NULL;
        CoInitialize(NULL);
        CreateDirectoryA("C:\\Games", NULL); CreateDirectoryA("C:\\Games\\Fifth", NULL); CreateDirectoryA("C:\\Games\\Fifth\\bin", NULL);
        GetModuleFileNameW(NULL, self, MAX_PATH);
        CopyFileW(self, L"C:\\Games\\Fifth\\bin\\fifth.exe", FALSE);
        if (CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link)) return 5;
        IShellLinkW_SetPath(link, L"C:\\Games\\Fifth\\bin\\fifth.exe");
        IShellLinkW_SetArguments(link, L"where");
        IShellLinkW_SetWorkingDirectory(link, L"%SystemDrive%\\Games\\Fifth");
        IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file);
        CreateDirectoryA("C:\\Users\\User\\Desktop", NULL);
        if (IPersistFile_Save(file, L"C:\\Users\\User\\Desktop\\Fifth Game.lnk", TRUE)) return 6;
        IPersistFile_Release(file); IShellLinkW_Release(link);
    }
    // As a launcher's setup does: a scheme for links, and a shortcut on the desktop that is one.
    if (strstr(line, "/link")) {
        HKEY k;
        char command[MAX_PATH + 40];
        GetModuleFileNameA(NULL, at, sizeof at);
        snprintf(command, sizeof command, "\"%s\" open \"%%1\"", at);
        if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\Classes\\testplay", 0, NULL, 0, KEY_WRITE, NULL, &k, NULL)) return 2;
        RegSetValueExA(k, "URL Protocol", 0, REG_SZ, (const BYTE *)"", 1);
        RegCloseKey(k);
        if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\Classes\\testplay\\shell\\open\\command", 0, NULL, 0, KEY_WRITE, NULL, &k, NULL)) return 3;
        RegSetValueExA(k, NULL, 0, REG_SZ, (const BYTE *)command, strlen(command) + 1);
        RegCloseKey(k);
        CreateDirectoryA("C:\\Users\\User\\Desktop", NULL);
        f = fopen("C:\\Users\\User\\Desktop\\Fourth Game.url", "w");
        if (!f) return 4;
        fputs("[InternetShortcut]\r\nURL=testplay://launch/635/0\r\nIconIndex=0\r\n", f);
        fclose(f);
    }
    return 0;
}
