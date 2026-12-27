// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// DXCore's adapters are DXGI's: the same LUID, name and memory. And gdi32's question for the memory's budget.
#include "program.hpp"
#include <dxgi1_4.h>

// mingw may lack dxcore_interface.h.
struct CoreAdapter : IUnknown {
    virtual bool STDMETHODCALLTYPE IsValid() = 0; virtual bool STDMETHODCALLTYPE IsAttributeSupported(const GUID &) = 0; virtual bool STDMETHODCALLTYPE IsPropertySupported(UINT) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProperty(UINT, size_t, void *) = 0; virtual HRESULT STDMETHODCALLTYPE GetPropertySize(UINT, size_t *) = 0; virtual bool STDMETHODCALLTYPE IsQueryStateSupported(UINT) = 0;
    virtual HRESULT STDMETHODCALLTYPE QueryState(UINT, size_t, const void *, size_t, void *) = 0; virtual bool STDMETHODCALLTYPE IsSetStateSupported(UINT) = 0; virtual HRESULT STDMETHODCALLTYPE SetState(UINT, size_t, const void *, size_t, const void *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFactory(REFIID, void **) = 0;
};
struct CoreList : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetAdapter(UINT, REFIID, void **) = 0; virtual UINT STDMETHODCALLTYPE GetAdapterCount() = 0; virtual bool STDMETHODCALLTYPE IsStale() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFactory(REFIID, void **) = 0; virtual HRESULT STDMETHODCALLTYPE Sort(UINT, const UINT *) = 0; virtual bool STDMETHODCALLTYPE IsAdapterPreferenceSupported(UINT) = 0;
};
typedef void (STDMETHODCALLTYPE *CoreTold)(UINT, IUnknown *, void *);
struct CoreFactory : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateAdapterList(UINT, const GUID *, REFIID, void **) = 0; virtual HRESULT STDMETHODCALLTYPE GetAdapterByLuid(const LUID &, REFIID, void **) = 0; virtual bool STDMETHODCALLTYPE IsNotificationTypeSupported(UINT) = 0;
    virtual HRESULT STDMETHODCALLTYPE RegisterEventNotification(IUnknown *, UINT, CoreTold, void *, UINT *) = 0; virtual HRESULT STDMETHODCALLTYPE UnregisterEventNotification(UINT) = 0;
};
static const GUID FACTORY = { 0x78EE5945, 0xC36E, 0x4B13, { 0xA6, 0x69, 0x00, 0x5D, 0xD1, 0x1C, 0x0F, 0x06 } }, LIST = { 0x526C7776, 0x40E9, 0x459B, { 0xB7, 0x11, 0xF3, 0x2A, 0xD7, 0x6D, 0xFC, 0x28 } },
    ADAPTER = { 0xF0DB4C7F, 0xFE5A, 0x42A2, { 0xBD, 0x62, 0xF2, 0xA6, 0xCF, 0x6F, 0xC8, 0x3E } }, D3D11 = { 0x8C47866B, 0x7583, 0x450D, { 0xF0, 0xF0, 0x6B, 0xAD, 0xA8, 0x95, 0xAF, 0x4B } },
    ML = { 0xB71B0D41, 0x1088, 0x422F, { 0xA2, 0x7C, 0x02, 0x50, 0xB7, 0xD3, 0xA9, 0x88 } };
static void STDMETHODCALLTYPE told(UINT, IUnknown *, void *) {}

void dxcore_part() {
    IDXGIFactory1 *g; IDXGIAdapter1 *first; IDXGIAdapter3 *three; DXGI_ADAPTER_DESC1 d; HRESULT (WINAPI *dxgi)(REFIID, void **) = reinterpret_cast<HRESULT (WINAPI *)(REFIID, void **)>(reinterpret_cast<void *>(GetProcAddress(LoadLibraryA("dxgi.dll"), "CreateDXGIFactory1")));
    if (dxgi(IID_PPV_ARGS(&g)) != S_OK || g->EnumAdapters1(0, &first) != S_OK) { printf("  no adapter\n"); return; }
    OK(first->GetDesc1(&d)); OK(first->QueryInterface(IID_PPV_ARGS(&three)));
    HRESULT (WINAPI *make)(REFIID, void **) = reinterpret_cast<HRESULT (WINAPI *)(REFIID, void **)>(reinterpret_cast<void *>(GetProcAddress(LoadLibraryA("dxcore.dll"), "DXCoreCreateAdapterFactory")));
    CoreFactory *f, *same; CoreList *l; CoreAdapter *a = NULL, *b; void *none = &d;
    IS(make(FACTORY, NULL), E_POINTER); IS(make(ADAPTER, &none), E_NOINTERFACE); CHECK(!none); OK(make(FACTORY, reinterpret_cast<void **>(&f))); OK(make(FACTORY, reinterpret_cast<void **>(&same))); CHECK(f == same); same->Release();
    IS(f->CreateAdapterList(0, &D3D11, LIST, reinterpret_cast<void **>(&l)), E_INVALIDARG); GUID two[] = { D3D11, ML };
    OK(f->CreateAdapterList(2, two, LIST, reinterpret_cast<void **>(&l))); IS(l->GetAdapterCount(), 0); l->Release();
    OK(f->CreateAdapterList(1, two, LIST, reinterpret_cast<void **>(&l))); CHECK(l->GetAdapterCount() >= 1 && !l->IsStale()); UINT hardware = 0; OK(l->Sort(1, &hardware)); IS(l->Sort(0, &hardware), E_INVALIDARG); IS(l->GetAdapter(99, ADAPTER, reinterpret_cast<void **>(&a)), E_INVALIDARG); CHECK(!a);
    OK(l->GetAdapter(0, ADAPTER, reinterpret_cast<void **>(&a))); OK(f->GetAdapterByLuid(d.AdapterLuid, ADAPTER, reinterpret_cast<void **>(&b))); CHECK(a == b); b->Release();
    LUID other = { 1, 2 }; IS(f->GetAdapterByLuid(other, ADAPTER, reinterpret_cast<void **>(&b)), E_INVALIDARG); CHECK(a->IsValid() && a->IsAttributeSupported(D3D11) && !a->IsAttributeSupported(ML));
    LUID luid = {}; OK(a->GetProperty(0, sizeof luid, &luid)); CHECK(!memcmp(&luid, &d.AdapterLuid, sizeof luid)); UINT64 memory = 0; OK(a->GetProperty(7, sizeof memory, &memory)); CHECK(memory == d.DedicatedVideoMemory); OK(a->GetProperty(9, sizeof memory, &memory)); CHECK(memory == d.SharedSystemMemory);
    size_t size = 0; char name[300]; WCHAR wide[300]; OK(a->GetPropertySize(2, &size)); IS(a->GetProperty(2, size - 1, name), E_INVALIDARG); OK(a->GetProperty(2, sizeof name, name)); CHECK(strlen(name) + 1 == size); MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, 300); CHECK(!wcscmp(wide, d.Description));
    UINT ids[4]; OK(a->GetProperty(3, sizeof ids, ids)); CHECK(ids[0] == d.VendorId && ids[1] == d.DeviceId && ids[2] == d.SubSysId && ids[3] == d.Revision); bool real = false; OK(a->GetProperty(11, 1, &real)); CHECK(real == !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE));
    IS(a->GetProperty(10, 1, &real), DXGI_ERROR_UNSUPPORTED); IS(a->GetProperty(999, 1, &real), DXGI_ERROR_INVALID_CALL); CHECK(a->IsPropertySupported(0) && !a->IsPropertySupported(10)); IS(a->GetProperty(0, 8, NULL), E_POINTER);
    UINT node[2] = {}; UINT64 budget[4] = {}; DXGI_QUERY_VIDEO_MEMORY_INFO info; OK(three->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)); CHECK(a->IsQueryStateSupported(1)); OK(a->QueryState(1, sizeof node, node, sizeof budget, budget)); CHECK(budget[0] && budget[0] == info.Budget); IS(a->QueryState(1, 4, node, sizeof budget, budget), E_INVALIDARG); IS(a->QueryState(6, 0, NULL, 8, budget), DXGI_ERROR_UNSUPPORTED);
    UINT cookie = 9; OK(f->RegisterEventNotification(a, 1, told, NULL, &cookie)); CHECK(cookie); OK(f->UnregisterEventNotification(cookie)); IS(f->UnregisterEventNotification(cookie), E_INVALIDARG); IS(f->RegisterEventNotification(a, 0, told, NULL, &cookie), E_INVALIDARG); IS(f->RegisterEventNotification(a, 2, told, NULL, &cookie), DXGI_ERROR_INVALID_CALL); CHECK(!cookie && !f->IsNotificationTypeSupported(2));
    // D3DKMT_ENUMADAPTERS2 and D3DKMT_QUERYVIDEOMEMORYINFO.
    struct { UINT handle; LUID luid; ULONG sources; BOOL precise; } one = {}; struct { ULONG n; void *to; } list = { 1, &one };
    struct { HANDLE process; UINT adapter, group; alignas(8) UINT64 budget, usage, reserved, available; UINT index; } q = {}; static_assert(sizeof q == 56, "D3DKMT_QUERYVIDEOMEMORYINFO");
    HMODULE gdi = GetModuleHandleA("gdi32.dll"); auto call = [&](const char *n, void *p) { return reinterpret_cast<LONG (WINAPI *)(void *)>(reinterpret_cast<void *>(GetProcAddress(gdi, n)))(p); };
    IS(call("D3DKMTEnumAdapters2", &list), 0); IS(call("D3DKMTQueryVideoMemoryInfo", &q), 0xC000000D); q.adapter = one.handle; IS(call("D3DKMTQueryVideoMemoryInfo", &q), 0); CHECK(q.budget == info.Budget && q.index == 0);
    CHECK(!reinterpret_cast<BOOLEAN (WINAPI *)()>(reinterpret_cast<void *>(GetProcAddress(gdi, "D3DKMTCheckExclusiveOwnership")))());
    IS(f->Release() > 0, 1); a->Release(); IS(l->Release(), 0); three->Release(); first->Release(); g->Release();
}
