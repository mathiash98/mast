// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/system/authz.c: authz.dll's checks, by the user's token and by SIDs alone, as Qt asks for them. The exit code is how many failed.

#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <authz.h>
#include <sddl.h>
#include <stdio.h>

static int failed;
#define CHECK(x) ((x) ? (void)0 : (void)(printf("FAIL line %d: %s (last error %lu)\n", __LINE__, #x, GetLastError()), failed++))

static AUTHZ_RESOURCE_MANAGER_HANDLE manager;
static PSECURITY_DESCRIPTOR of(const char *text) { PSECURITY_DESCRIPTOR d = NULL; if (!ConvertStringSecurityDescriptorToSecurityDescriptorA(text, 1, &d, NULL)) printf("FAIL: no descriptor of %s\n", text), failed++; return d; }
static AUTHZ_CLIENT_CONTEXT_HANDLE by(const char *sid) {
    PSID p; AUTHZ_CLIENT_CONTEXT_HANDLE c = NULL; LUID none = {0, 0};
    CHECK(ConvertStringSidToSidA(sid, &p)), CHECK(AuthzInitializeContextFromSid(AUTHZ_SKIP_TOKEN_GROUPS, p, manager, NULL, none, NULL, &c)), LocalFree(p);
    return c;
}
// What is granted of `want`, and the entry's error.
static DWORD asks(AUTHZ_CLIENT_CONTEXT_HANDLE c, DWORD want, PSECURITY_DESCRIPTOR d, PSECURITY_DESCRIPTOR more, DWORD *error) {
    DWORD mask = 0xDEAD, audit = 7, e = 0xDEAD;
    AUTHZ_ACCESS_REQUEST r = {want, NULL, NULL, 0, NULL};
    AUTHZ_ACCESS_REPLY a = {1, &mask, &audit, &e};
    if (!AuthzAccessCheck(0, c, &r, NULL, d, more ? &more : NULL, more ? 1 : 0, &a, NULL)) return 0xBAD;
    if (error) *error = e;
    CHECK(audit == 0);
    return mask;
}

int main(void) {
    LUID none = {0, 0};
    DWORD e;
    CHECK(!AuthzInitializeResourceManager(0, NULL, NULL, NULL, NULL, &manager) && GetLastError() == ERROR_PRIVILEGE_NOT_HELD && !manager);
    CHECK(AuthzInitializeResourceManager(AUTHZ_RM_FLAG_NO_AUDIT, NULL, NULL, NULL, L"Test", &manager) && manager);
    if (!manager) return 100;
    AUTHZ_CLIENT_CONTEXT_HANDLE all = by("S-1-1-0"), users = by("S-1-5-32-545"), system = by("S-1-5-18");
    // System owns it; everybody reads, users write too, and nobody of the users deletes.
    PSECURITY_DESCRIPTOR d = of("O:SYG:SYD:(D;;0x10000;;;BU)(A;;0x120089;;;WD)(A;;0x130116;;;BU)(A;IO;0x1F01FF;;;WD)");
    CHECK(asks(all, MAXIMUM_ALLOWED, d, NULL, &e) == 0x120089 && e == 0);
    CHECK(asks(users, MAXIMUM_ALLOWED, d, NULL, &e) == 0x120116 && e == 0);
    CHECK(asks(all, 1, d, NULL, &e) == 1 && e == 0), CHECK(asks(all, 3, d, NULL, &e) == 0 && e == ERROR_ACCESS_DENIED);
    CHECK(asks(users, 0x10000, d, NULL, &e) == 0 && e == ERROR_ACCESS_DENIED), CHECK(asks(all, 0, d, NULL, &e) == 0 && e == ERROR_ACCESS_DENIED);
    CHECK(asks(all, ACCESS_SYSTEM_SECURITY, d, NULL, &e) == 0 && e == ERROR_PRIVILEGE_NOT_HELD);
    // The owner may always read and change who may.
    CHECK(asks(system, MAXIMUM_ALLOWED, d, NULL, &e) == (READ_CONTROL | WRITE_DAC) && e == 0);
    PSECURITY_DESCRIPTOR limited = of("O:SYG:SYD:(A;;0x20000;;;OW)");
    CHECK(asks(system, MAXIMUM_ALLOWED, limited, NULL, &e) == READ_CONTROL && e == 0);
    // Another descriptor's entries come after the first one's.
    PSECURITY_DESCRIPTOR more = of("O:SYG:SYD:(A;;0x10002;;;BU)(A;;0x2;;;WD)");
    CHECK(asks(all, MAXIMUM_ALLOWED, d, more, &e) == 0x12008B), CHECK(asks(users, MAXIMUM_ALLOWED, d, more, &e) == 0x120116);
    // No DACL at all, an empty one, and none that is given.
    PSECURITY_DESCRIPTOR open = of("O:SYG:SYD:NO_ACCESS_CONTROL"), closed = of("O:SYG:SYD:"), without = of("O:SYG:SY");
    CHECK(asks(all, 0x1F01FF, open, NULL, &e) == 0x1F01FF && e == 0), CHECK(asks(all, MAXIMUM_ALLOWED, closed, NULL, &e) == 0 && e == ERROR_ACCESS_DENIED);
    CHECK(asks(all, 1, without, NULL, &e) == 0xBAD && GetLastError() == ERROR_INVALID_PARAMETER);

    // The user's token has the groups Everyone and Users.
    HANDLE t;
    AUTHZ_CLIENT_CONTEXT_HANDLE me = NULL, same = NULL;
    BYTE room[128];
    CHECK(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t));
    CHECK(AuthzInitializeContextFromToken(0, t, manager, NULL, none, NULL, &me) && me);
    CHECK(asks(me, MAXIMUM_ALLOWED, d, NULL, &e) == 0x12019F && e == 0);
    CHECK(GetTokenInformation(t, TokenUser, room, sizeof room, &e));
    CHECK(AuthzInitializeContextFromSid(0, ((TOKEN_USER *)room)->User.Sid, manager, NULL, none, NULL, &same) && same);
    CloseHandle(t);
    CHECK(asks(same, MAXIMUM_ALLOWED, d, NULL, &e) == 0x12019F && e == 0), CHECK(asks(me, MAXIMUM_ALLOWED, d, NULL, &e) == 0x12019F);

    // A check that is kept, for two entries.
    DWORD masks[2] = {9, 9}, errors[2] = {9, 9};
    AUTHZ_ACCESS_REQUEST r = {MAXIMUM_ALLOWED, NULL, NULL, 0, NULL};
    AUTHZ_ACCESS_REPLY a = {2, masks, NULL, errors};
    AUTHZ_ACCESS_CHECK_RESULTS_HANDLE found = NULL;
    CHECK(AuthzAccessCheck(0, all, &r, NULL, d, NULL, 0, &a, &found) && found), CHECK(masks[0] == 0x120089 && masks[1] == 0x120089 && !errors[0] && !errors[1]);
    r.DesiredAccess = 2;
    CHECK(AuthzCachedAccessCheck(0, found, &r, NULL, &a) && masks[0] == 0 && errors[1] == ERROR_ACCESS_DENIED);
    r.DesiredAccess = 8;
    CHECK(AuthzCachedAccessCheck(0, found, &r, NULL, &a) && masks[1] == 8 && errors[0] == 0);
    CHECK(AuthzFreeHandle(found)), CHECK(!AuthzFreeHandle(found));

    CHECK(AuthzFreeContext(all) && AuthzFreeContext(users) && AuthzFreeContext(system) && AuthzFreeContext(me) && AuthzFreeContext(same));
    CHECK(!AuthzFreeContext(me)), CHECK(asks(all, 1, d, NULL, NULL) == 0xBAD), CHECK(AuthzFreeResourceManager(manager));
    printf("authz: %d failed\n", failed);
    return failed;
}
