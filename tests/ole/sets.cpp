// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Property sets in compound files.
#include "check.h"
#include <propidl.h>

static void sets() {
    IStorage *g; IPropertySetStorage *a; IPropertyStorage *p; PROPSPEC s[6]; PROPVARIANT v[6], r[6]; DeleteFileW(L"sets.cfb");
    IS(StgCreateStorageEx(L"sets.cfb", STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, STGFMT_STORAGE, 0, NULL, NULL, IID_IStorage, (void **)&g), S_OK); if (!g) return; IS(g->QueryInterface(IID_IPropertySetStorage, (void **)&a), S_OK);
    IS(a->Create(FMTID_SummaryInformation, NULL, PROPSETFLAG_ANSI, STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, &p), S_OK); if (!p) return;
    for (int i = 0; i < 6; i++) { s[i].ulKind = PRSPEC_PROPID; s[i].propid = 2 + i; PropVariantInit(&v[i]); }
    v[0].vt = VT_LPSTR; v[0].pszVal = (LPSTR)"Title"; v[1].vt = VT_LPWSTR; v[1].pwszVal = (LPWSTR)L"Wide \x4E2D"; v[2].vt = VT_I4; v[2].lVal = -5; v[3].vt = VT_FILETIME; v[3].filetime.dwLowDateTime = 77; v[4].vt = VT_BOOL; v[4].boolVal = VARIANT_TRUE;
    SHORT list[] = {1, 2, 3}; v[5].vt = VT_VECTOR | VT_I2; v[5].cai.cElems = 3; v[5].cai.pElems = list; IS(p->WriteMultiple(6, s, v, 2), S_OK); IS(p->Commit(STGC_DEFAULT), S_OK); p->Release(); a->Release(); IS(g->Commit(STGC_DEFAULT), S_OK); CHECK(g->Release() == 0);
    IS(StgOpenStorage(L"sets.cfb", NULL, STGM_READ | STGM_SHARE_EXCLUSIVE, NULL, 0, &g), S_OK); if (!g) return; IS(g->QueryInterface(IID_IPropertySetStorage, (void **)&a), S_OK); IS(a->Open(FMTID_SummaryInformation, STGM_READ | STGM_SHARE_EXCLUSIVE, &p), S_OK); if (!p) return;
    IS(p->ReadMultiple(6, s, r), S_OK); CHECK(r[0].vt == VT_LPSTR && !strcmp(r[0].pszVal, "Title")); CHECK(r[1].vt == VT_LPWSTR && !wcscmp(r[1].pwszVal, L"Wide \x4E2D")); CHECK(r[2].lVal == -5 && r[3].filetime.dwLowDateTime == 77 && r[4].boolVal == VARIANT_TRUE); CHECK(r[5].cai.cElems == 3 && r[5].cai.pElems[2] == 3); IS(FreePropVariantArray(6, r), S_OK);
    PROPSPEC none = {PRSPEC_PROPID, {99}}; IS(p->ReadMultiple(1, &none, r), S_FALSE); IS(p->WriteMultiple(1, s, v, 2), STG_E_ACCESSDENIED); STATPROPSETSTG t; IS(p->Stat(&t), S_OK); CHECK(IsEqualGUID(t.fmtid, FMTID_SummaryInformation)); p->Release();
    IEnumSTATPROPSETSTG *e; STATPROPSETSTG one; ULONG n; IS(a->Enum(&e), S_OK); IS(e->Next(1, &one, &n), S_OK); CHECK(IsEqualGUID(one.fmtid, FMTID_SummaryInformation)); IS(e->Next(1, &one, &n), S_FALSE); e->Release(); IS(a->Open(FMTID_DocSummaryInformation, STGM_READ | STGM_SHARE_EXCLUSIVE, &p), STG_E_FILENOTFOUND); a->Release(); CHECK(g->Release() == 0);
}
// A set of a broken file whose variants are in each other, without a vector, writes nothing past its own.
static void broken() {
    const unsigned deep = 150, body = 4 * deep + 8, section = 16 + body, all = 48 + section; std::vector<char> m(all); unsigned *u = (unsigned *)m.data(), *q = u + 12;
    u[0] = 0xFFFE; u[1] = 0x2000A; u[6] = 1; memcpy(m.data() + 28, &FMTID_SummaryInformation, 16); u[11] = 48; *q++ = section; *q++ = 1; *q++ = 2; *q++ = 16;
    for (unsigned i = 0; i < deep; i++) *q++ = VT_VARIANT;
    *q++ = VT_I4; *q++ = 0x41414141;
    IStream *s; IS(CreateStreamOnHGlobal(NULL, TRUE, &s), S_OK); s->Write(m.data(), all, NULL); LARGE_INTEGER zero = {}; s->Seek(zero, STREAM_SEEK_SET, NULL);
    // Blocks of a PROPVARIANT's size on both sides of any that the reading takes.
    const int n = 4000; static unsigned char *b[n]; const size_t size = sizeof(PROPVARIANT); for (int i = 0; i < n; i++) { b[i] = (unsigned char *)HeapAlloc(GetProcessHeap(), 0, size); memset(b[i], 0xEE, size); }
    for (int i = 0; i < n; i += 2) HeapFree(GetProcessHeap(), 0, b[i]);
    IPropertyStorage *p = NULL; if (SUCCEEDED(StgOpenPropStg(s, FMTID_SummaryInformation, 0, 0, &p)) && p) { PROPSPEC w = {PRSPEC_PROPID, {2}}; PROPVARIANT v; IS(p->ReadMultiple(1, &w, &v), S_FALSE); p->Release(); }
    int bad = 0; for (int i = 1; i < n; i += 2) { for (size_t k = 0; k < size; k++) bad += b[i][k] != 0xEE; HeapFree(GetProcessHeap(), 0, b[i]); }
    IS(bad, 0); s->Release();
}
static const Test tests[] = { { "sets", sets }, { "broken", broken } };
int main(int n, char **v) { CoInitialize(NULL); return run_all(tests, 2, n, v); }
