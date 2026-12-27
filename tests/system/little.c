// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/system/little.c: dial-up connections, of which there are none, and the physical monitors of dxva2.dll, which can't be told anything; the control
// set by its number, and what a root certificate without a list of uses says. The exit code is how many checks failed.

#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>

static int failed;
#define CHECK(x) ((x) ? (void)0 : (void)(printf("FAIL line %d: %s (last error %lx)\n", __LINE__, #x, GetLastError()), failed++))
#pragma pack(push, 1)
typedef struct { HANDLE it; WCHAR name[128]; } Physical;
#pragma pack(pop)
#define GET(result, name, ...) result (WINAPI *name)(__VA_ARGS__) = (void *)GetProcAddress(m, #name); CHECK(name); if (!name) return 100

int main(void) {
    HMODULE m = LoadLibraryA("rasapi32.dll");
    GET(DWORD, RasEnumConnectionsA, void *, DWORD *, DWORD *);
    GET(DWORD, RasEnumEntriesW, void *, void *, void *, DWORD *, DWORD *);
    GET(DWORD, RasHangUpW, HANDLE);
    DWORD list[200] = {412}, size = 0, count = 7;
    CHECK(RasEnumConnectionsA(NULL, &size, &count) == 0 && size == 0 && count == 0);
    size = sizeof list, count = 7;
    CHECK(RasEnumConnectionsA(list, &size, &count) == 0 && count == 0);
    size = sizeof list, list[0] = 0;
    CHECK(RasEnumConnectionsA(list, &size, &count) == 632), CHECK(RasEnumConnectionsA(NULL, NULL, &count) == ERROR_INVALID_PARAMETER);
    size = 0, count = 7;
    CHECK(RasEnumEntriesW(NULL, NULL, NULL, &size, &count) == 0 && count == 0), CHECK(RasHangUpW((HANDLE)5) == ERROR_INVALID_HANDLE);

    m = LoadLibraryA("dxva2.dll");
    GET(BOOL, GetNumberOfPhysicalMonitorsFromHMONITOR, HMONITOR, DWORD *);
    GET(BOOL, GetPhysicalMonitorsFromHMONITOR, HMONITOR, DWORD, Physical *);
    GET(BOOL, DestroyPhysicalMonitors, DWORD, Physical *);
    GET(BOOL, GetTimingReport, HANDLE, void *);
    POINT zero = {0, 0};
    HMONITOR h = MonitorFromPoint(zero, MONITOR_DEFAULTTOPRIMARY);
    Physical p[2];
    memset(p, 0x5A, sizeof p);
    CHECK(GetNumberOfPhysicalMonitorsFromHMONITOR(h, &count) && count == 1), CHECK(!GetNumberOfPhysicalMonitorsFromHMONITOR((HMONITOR)3, &count));
    CHECK(GetPhysicalMonitorsFromHMONITOR(h, 1, p) && p[0].it && !lstrcmpW(p[0].name, L"Generic PnP Monitor") && p[0].name[127] == 0);
    CHECK(((BYTE *)&p[1])[0] == 0x5A), CHECK(!GetPhysicalMonitorsFromHMONITOR(h, 0, p));
    CHECK(!GetTimingReport(p[0].it, list) && GetLastError() == 0xC0262580), CHECK(!GetTimingReport((HANDLE)77, list) && GetLastError() == 0xC026258C);
    CHECK(DestroyPhysicalMonitors(1, p)), CHECK(!DestroyPhysicalMonitors(2, p));

    // SYSTEM\\ControlSet001 is CurrentControlSet.
    HKEY one, other;
    BYTE a[8] = {1}, b[8] = {2};
    DWORD an = 8, bn = 8;
#define CARD "\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\0000"
    CHECK(!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\ControlSet001" CARD, 0, KEY_READ, &one) && !RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet" CARD, 0, KEY_READ, &other));
    CHECK(!RegQueryValueExA(one, "HardwareInformation.qwMemorySize", NULL, NULL, a, &an) && !RegQueryValueExA(other, "HardwareInformation.qwMemorySize", NULL, NULL, b, &bn));
    CHECK(an == 8 && !memcmp(a, b, 8)), RegCloseKey(one), RegCloseKey(other);
    CHECK(!RegCreateKeyA(HKEY_LOCAL_MACHINE, "SYSTEM\\ControlSet001\\Control\\MastLittle", &one)), RegCloseKey(one);
    CHECK(!RegOpenKeyA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\MastLittle", &one)), RegCloseKey(one);
    CHECK(!RegDeleteKeyA(HKEY_LOCAL_MACHINE, "SYSTEM\\ControlSet001\\Control\\MastLittle"));
    CHECK(RegOpenKeyA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\MastLittle", &one) == ERROR_FILE_NOT_FOUND);
    CHECK(RegOpenKeyA(HKEY_LOCAL_MACHINE, "SOFTWARE\\ControlSet001", &one) == ERROR_FILE_NOT_FOUND);
    an = sizeof count, CHECK(!RegGetValueA(HKEY_LOCAL_MACHINE, "SYSTEM\\Select", "Current", RRF_RT_REG_DWORD, NULL, &count, &an) && count == 1);

    // A root without a list of uses is good for all: with both lists asked for, a success that says so; with one of them, a failure.
    HCERTSTORE roots = CertOpenSystemStoreA(0, "ROOT");
    PCCERT_CONTEXT c = NULL;
    int seen = 0;
    while ((c = CertEnumCertificatesInStore(roots, c))) {
        if (CertFindExtension("2.5.29.37", c->pCertInfo->cExtension, c->pCertInfo->rgExtension)) continue;
        seen++, size = 0;
        CHECK(c->dwCertEncodingType == X509_ASN_ENCODING);
        CHECK(!CertGetEnhancedKeyUsage(c, CERT_FIND_EXT_ONLY_ENHKEY_USAGE_FLAG, NULL, &size) && GetLastError() == (DWORD)CRYPT_E_NOT_FOUND);
        CHECK(!CertGetEnhancedKeyUsage(c, CERT_FIND_PROP_ONLY_ENHKEY_USAGE_FLAG, NULL, &size) && GetLastError() == (DWORD)CRYPT_E_NOT_FOUND);
        CHECK(CertGetEnhancedKeyUsage(c, 0, NULL, &size) && size >= sizeof(CERT_ENHKEY_USAGE) && GetLastError() == (DWORD)CRYPT_E_NOT_FOUND);
    }
    CHECK(seen > 20), CertCloseStore(roots, 0);
    printf("dial-up, physical monitors, the control set and roots: %d failed\n", failed);
    return failed;
}
