// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/graphics/share.cpp: textures and fences that devices, Direct3D 11 with 12, and processes share, and small answers of DXGI's
// that programs wait for. It opens no window.
//   share.exe             all of it; it starts itself for the other process
//   share.exe refused     where the system refuses names: what one process does alone still works, and the rest fails politely
//   share.exe late        a shared texture after an ordinary one was asked for the same interface, and what every engine says of
//                         resources that it could have given up and of the end of its work

#include <windows.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

static int wrong, asked;
#define CHECK(is, ...) do { asked++; if (!(is)) { wrong++; printf("wrong, line %d: %s ", __LINE__, #is); printf(" " __VA_ARGS__); printf("\n"); } } while (0)
#define OK(call) do { asked++; HRESULT r_ = (call); if (r_ != S_OK) { wrong++; printf("wrong, line %d: %08lX of %s\n", __LINE__, (unsigned long)r_, #call); } } while (0)
#define IS(call, what) do { asked++; HRESULT r_ = (call); if (r_ != (HRESULT)(what)) { wrong++; printf("wrong, line %d: %08lX and not %s of %s\n", __LINE__, (unsigned long)r_, #what, #call); } } while (0)

template <class T> struct P {
    T *p = nullptr;
    P() {}
    P(const P &) = delete;
    ~P() { drop(); }
    void drop() { if (p) p->Release(); p = nullptr; }
    T *operator->() const { return p; }
    operator T *() const { return p; }
    T **out() { drop(); return &p; }
    void **any() { return (void **)out(); }
    template <class From> HRESULT of(From *f) { return f ? f->QueryInterface(__uuidof(T), any()) : E_POINTER; }
};
#define ID(of) __uuidof(*(of).p), (of).any()

enum { SIDE = 64 };
struct D11 {
    P<ID3D11Device> d;
    P<ID3D11Device5> d5;
    P<ID3D11DeviceContext> c;
    P<ID3D11DeviceContext4> c4;
    D11() {
        OK(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, d.out(), nullptr, c.out()));
        if (!d) { printf("no device\n"); exit(1); }
        OK(d5.of(d.p));
        OK(c4.of(c.p));
    }
    HRESULT texture(UINT misc, P<ID3D11Texture2D> &t, UINT mips = 1, UINT slices = 1, UINT samples = 1, UINT bind = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET) {
        D3D11_TEXTURE2D_DESC desc = { SIDE, SIDE, mips, slices, DXGI_FORMAT_B8G8R8A8_UNORM, { samples, 0 }, D3D11_USAGE_DEFAULT, bind, 0, misc };
        return d->CreateTexture2D(&desc, nullptr, t.out());
    }
    void fill(ID3D11Texture2D *t, uint32_t with) {
        static uint32_t row[SIDE * SIDE];
        for (uint32_t &x : row) x = with;
        c->UpdateSubresource(t, 0, nullptr, row, SIDE * 4, 0);
        c->Flush();
    }
    uint32_t read(ID3D11Texture2D *t) {
        P<ID3D11Texture2D> s;
        D3D11_TEXTURE2D_DESC desc;
        t->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING, desc.BindFlags = 0, desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ, desc.MiscFlags = 0;
        if (d->CreateTexture2D(&desc, nullptr, s.out())) return 0xBAD;
        c->CopyResource(s, t);
        D3D11_MAPPED_SUBRESOURCE m;
        if (c->Map(s, 0, D3D11_MAP_READ, 0, &m)) return 0xBAD1;
        uint32_t v = ((uint32_t *)((char *)m.pData + 5 * m.RowPitch))[7];
        c->Unmap(s, 0);
        return v;
    }
    // All that was given to the queue is done.
    void finish() {
        P<IDXGIDevice2> g;
        HANDLE e = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        OK(g.of(d.p));
        OK(g->EnqueueSetEvent(e));
        CHECK(WaitForSingleObject(e, 5000) == 0);
        CloseHandle(e);
    }
};
struct D12 {
    P<ID3D12Device> d;
    P<ID3D12CommandQueue> q;
    P<ID3D12CommandAllocator> a;
    P<ID3D12GraphicsCommandList> l;
    P<ID3D12Fence> done;
    UINT64 value = 0;
    D12() {
        OK(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, ID(d)));
        if (!d) { printf("no device 12\n"); exit(1); }
        D3D12_COMMAND_QUEUE_DESC desc = {};
        OK(d->CreateCommandQueue(&desc, ID(q)));
        OK(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, ID(a)));
        OK(d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, ID(l)));
        OK(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, ID(done)));
    }
    void run() {
        OK(l->Close());
        ID3D12CommandList *all[] = { l };
        q->ExecuteCommandLists(1, all);
        q->Signal(done, ++value);
        done->SetEventOnCompletion(value, nullptr);
        OK(a->Reset());
        OK(l->Reset(a, nullptr));
    }
    HRESULT texture(D3D12_HEAP_FLAGS flags, P<ID3D12Resource> &t, UINT16 mips = 1, UINT16 slices = 1) {
        D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
        D3D12_RESOURCE_DESC desc = { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, SIDE, SIDE, slices, mips, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D12_TEXTURE_LAYOUT_UNKNOWN,
            D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS };
        return d->CreateCommittedResource(&heap, flags, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, ID(t));
    }
    void clear(ID3D12Resource *t, float blue) {
        P<ID3D12DescriptorHeap> h;
        D3D12_DESCRIPTOR_HEAP_DESC desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1 };
        OK(d->CreateDescriptorHeap(&desc, ID(h)));
        D3D12_CPU_DESCRIPTOR_HANDLE at = h->GetCPUDescriptorHandleForHeapStart();
        d->CreateRenderTargetView(t, nullptr, at);
        const float color[4] = { 0, 0, blue, 1 };
        l->ClearRenderTargetView(at, color, 0, nullptr);
        run();
    }
    uint32_t read(ID3D12Resource *t) {
        P<ID3D12Resource> b;
        D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_READBACK };
        D3D12_RESOURCE_DESC desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, 65536, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE };
        if (d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, ID(b))) return 0xBAD;
        D3D12_TEXTURE_COPY_LOCATION from = {}, to = {};
        from.pResource = t, from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.pResource = b, to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint.Footprint = { DXGI_FORMAT_B8G8R8A8_UNORM, SIDE, SIDE, 1, 256 };
        l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        run();
        uint32_t *v = nullptr;
        if (b->Map(0, nullptr, (void **)&v)) return 0xBAD1;
        return v[5 * 64 + 7];
    }
};

enum { ACCESS = (int)(DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE), NT = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE, KEYED = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX, NT_KEYED = KEYED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE };
static HRESULT give(IUnknown *t, HANDLE *h, const wchar_t *name = nullptr, const SECURITY_ATTRIBUTES *with = nullptr) {
    P<IDXGIResource1> r;
    HRESULT e = r.of(t);
    return e ? e : r->CreateSharedHandle(with, ACCESS, name, h);
}

// What programs wait for or read without looking at the HRESULT.
static void answers() {
    D11 a;
    P<IDXGIDevice2> g;
    OK(g.of(a.d.p));
    P<ID3D11Texture2D> t;
    OK(a.texture(0, t));
    P<IDXGIResource> r;
    OK(r.of(t.p));
    IDXGIResource *one[] = { r };
    BOOL lost = 0x5A5A5A5A;
    OK(g->OfferResources(1, one, DXGI_OFFER_RESOURCE_PRIORITY_NORMAL));
    OK(g->ReclaimResources(1, one, &lost));
    CHECK(lost == FALSE, "%x", lost);
    OK(g->ReclaimResources(1, one, nullptr));
    a.fill(t, 1);
    a.finish();
    IS(g->EnqueueSetEvent(nullptr), E_INVALIDARG);
    INT priority = 99;
    OK(g->SetGPUThreadPriority(3));
    OK(g->GetGPUThreadPriority(&priority));
    CHECK(priority == 3);
    P<ID3D11Device4> d4;
    OK(d4.of(a.d.p));
    HANDLE e = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD cookie = 0;
    OK(d4->RegisterDeviceRemovedEvent(e, &cookie));
    CHECK(cookie != 0);
    d4->UnregisterDeviceRemoved(cookie);
    CloseHandle(e);
    P<IDXGIAdapter> adapter;
    P<IDXGIOutput> o;
    OK(g->GetAdapter(adapter.out()));
    if (adapter->EnumOutputs(0, o.out()) == S_OK) {
        DXGI_OUTPUT_DESC desc;
        OK(o->GetDesc(&desc));
        CHECK(desc.Rotation == DXGI_MODE_ROTATION_IDENTITY, "%d", desc.Rotation);
    }
    // Of several displays as one there are none, as NVIDIA's nvapi.h describes the answer.
    HMODULE nvapi = LoadLibraryA(sizeof(void *) == 8 ? "nvapi64.dll" : "nvapi.dll");
    void *(__cdecl *query)(UINT) = nvapi ? (void *(__cdecl *)(UINT))(void *)GetProcAddress(nvapi, "nvapi_QueryInterface") : nullptr;
    int(__cdecl *topology)(uint32_t *, uint32_t *, int32_t *, int32_t *) = query ? (int(__cdecl *)(uint32_t *, uint32_t *, int32_t *, int32_t *))query(0xEC32944E) : nullptr;
    CHECK(topology != nullptr);
    if (topology) {
        uint32_t brief[4] = { 16 | 1 << 16, 7, 7, 7 }, setting[6] = { 24 | 2 << 16, 7, 7, 7, 7, 7 }, older[6] = { 20 | 1 << 16, 7, 7, 7, 7, 7 };
        int32_t x = 7, y = 7;
        CHECK(topology(brief, setting, &x, &y) == 0 && !brief[1] && !brief[2] && !brief[3] && !setting[1] && !setting[5] && !x && !y);
        CHECK(topology(brief, older, &x, &y) == 0 && !older[4] && older[5] == 7);
        brief[0] = 5;
        CHECK(topology(brief, setting, &x, &y) == -9 && topology(nullptr, setting, &x, &y) == -5);
    }
}

// The older kind: a number and no handle, good as long as a texture of it lives.
static void older() {
    D11 a, b;
    P<ID3D11Texture2D> t, same, other;
    P<IDXGIResource> r;
    HANDLE h = nullptr, again = nullptr, copy = nullptr;
    OK(a.texture(D3D11_RESOURCE_MISC_SHARED, t));
    OK(r.of(t.p));
    OK(r->GetSharedHandle(&h));
    OK(r->GetSharedHandle(&again));
    CHECK(h && h == again);
    a.fill(t, 0xFF112233);
    a.finish();
    OK(a.d->OpenSharedResource(h, ID(same)));
    OK(b.d->OpenSharedResource(h, ID(other)));
    if (same) CHECK(a.read(same) == 0xFF112233, "%x", a.read(same));
    if (other) CHECK(b.read(other) == 0xFF112233, "%x", b.read(other));
    CHECK(!DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS));
    OK(a.texture(NT, t));
    OK(r.of(t.p));
    IS(r->GetSharedHandle(&h), E_INVALIDARG);
}

static void within() {
    D11 a, b;
    P<ID3D11Texture2D> t, u;
    P<ID3D11Device1> d1;
    P<ID3D11Texture2D> named;
    HANDLE h = nullptr, copy = nullptr, second = nullptr;
    OK(a.texture(NT, t));
    OK(give(t, &h));
    a.fill(t, 0xFF445566);
    a.finish();
    OK(b.d5->OpenSharedResource1(h, ID(u)));
    if (u) CHECK(b.read(u) == 0xFF445566, "%x", b.read(u));
    // It is a handle as any other.
    CHECK(DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS) && copy != h);
    CHECK(CloseHandle(h));
    IS(b.d5->OpenSharedResource1(h, ID(u)), E_INVALIDARG);
    // What it names lives as long as it does, though every texture of it is gone, and for some time.
    u.drop(), t.drop();
    a.finish(), b.finish();
    Sleep(2500);
    OK(b.d5->OpenSharedResource1(copy, ID(u)));
    if (u) CHECK(b.read(u) == 0xFF445566, "%x", b.read(u));
    u.drop();
    CHECK(CloseHandle(copy));
    // Names, which one thing at a time has.
    wchar_t name[64];
    swprintf(name, 64, L"Local\\Mast share %lu", GetCurrentProcessId());
    for (int i = 0; i < 3; i++) {
        OK(a.texture(NT, t));
        OK(give(t, &h, name));
        a.fill(t, 0xFF000001 + i);
        a.finish();
        OK(b.d5->OpenSharedResourceByName(name, ACCESS, ID(named)));
        if (named) CHECK(b.read(named) == 0xFF000001u + i, "%x", b.read(named));
        P<ID3D11Texture2D> another;
        OK(a.texture(NT, another));
        IS(give(another, &second, name), DXGI_ERROR_NAME_ALREADY_EXISTS);
        named.drop(), t.drop();
        CHECK(CloseHandle(h));
    }
    IS(b.d5->OpenSharedResourceByName(L"no such name", ACCESS, ID(named)), E_INVALIDARG);
    // Others aren't textures.
    HANDLE e = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    IS(b.d5->OpenSharedResource1(e, ID(u)), E_INVALIDARG);
    IS(b.d5->OpenSharedResource1(nullptr, ID(u)), E_INVALIDARG);
    CloseHandle(e);
    // Every texture is made, whether or not it can be shared.
    P<ID3D11Texture2D> x;
    OK(a.texture(NT, x, 0));
    IS(a.texture(NT | KEYED, x), E_INVALIDARG);   // the two kinds exclude each other
    OK(a.texture(D3D11_RESOURCE_MISC_SHARED, x, 1, 2));
    OK(a.texture(NT_KEYED, x, 1, 6));
    OK(a.texture(NT, x, 1, 1, 4));
    OK(a.texture(D3D11_RESOURCE_MISC_SHARED, x, 1, 1, 1, D3D11_BIND_SHADER_RESOURCE));
    D3D11_TEXTURE2D_DESC depth = { SIDE, SIDE, 1, 1, DXGI_FORMAT_D32_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, D3D11_RESOURCE_MISC_SHARED };
    OK(a.d->CreateTexture2D(&depth, nullptr, x.out()));
    D3D11_TEXTURE2D_DESC blocks = { SIDE, SIDE, 1, 1, DXGI_FORMAT_BC1_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_SHARED };
    OK(a.d->CreateTexture2D(&blocks, nullptr, x.out()));
    P<ID3D11Texture3D> volume;
    D3D11_TEXTURE3D_DESC deep = { 16, 16, 16, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_SHARED };
    OK(a.d->CreateTexture3D(&deep, nullptr, volume.out()));
}

struct Other { ID3D11Texture2D *t; HRESULT got, let; DWORD waited; };
static DWORD WINAPI other_side(void *at) {
    Other *o = (Other *)at;
    P<IDXGIKeyedMutex> m;
    m.of(o->t);
    DWORD from = GetTickCount();
    o->got = m->AcquireSync(1, 5000);
    o->waited = GetTickCount() - from;
    o->let = m->ReleaseSync(2);
    return 0;
}
static void keyed() {
    D11 a, b;
    P<ID3D11Texture2D> t, u;
    P<IDXGIKeyedMutex> mine, its;
    HANDLE h = nullptr;
    OK(a.texture(NT_KEYED, t));
    OK(mine.of(t.p));
    OK(give(t, &h));
    OK(b.d5->OpenSharedResource1(h, ID(u)));
    if (!mine || !u) return;
    OK(its.of(u.p));
    OK(mine->AcquireSync(0, INFINITE));
    IS(its->AcquireSync(0, 0), WAIT_TIMEOUT);
    IS(its->ReleaseSync(0), DXGI_ERROR_INVALID_CALL);
    a.fill(t, 0xFF778899);
    // The other device waits for the key on a thread of its own.
    Other o = { u, E_FAIL, E_FAIL, 0 };
    HANDLE thread = CreateThread(nullptr, 0, other_side, &o, 0, nullptr);
    Sleep(300);
    OK(mine->ReleaseSync(1));
    CHECK(WaitForSingleObject(thread, 6000) == 0);
    CloseHandle(thread);
    CHECK(o.got == S_OK && o.let == S_OK && o.waited >= 200 && o.waited < 3000, "%lx %lx %lu", o.got, o.let, o.waited);
    OK(its->AcquireSync(2, 1000));
    CHECK(b.read(u) == 0xFF778899, "%x", b.read(u));
    OK(its->ReleaseSync(0));
    CloseHandle(h);
    // And with the older kind of handle.
    P<IDXGIResource> r;
    OK(a.texture(KEYED, t));
    OK(r.of(t.p));
    OK(r->GetSharedHandle(&h));
    OK(b.d->OpenSharedResource(h, ID(u)));
    OK(mine.of(t.p));
    OK(its.of(u.p));
    if (its && mine) {
        OK(mine->AcquireSync(0, 0));
        OK(mine->ReleaseSync(7));
        OK(its->AcquireSync(7, 0));
        OK(its->ReleaseSync(0));
    }
}

static void fences() {
    D11 a, b;
    D12 twelve;
    P<ID3D11Fence> f, g;
    P<ID3D12Fence> f12;
    HANDLE h = nullptr, e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    OK(a.d5->CreateFence(3, D3D11_FENCE_FLAG_SHARED, ID(f)));
    OK(f->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &h));
    OK(b.d5->OpenSharedFence(h, ID(g)));
    OK(twelve.d->OpenSharedHandle(h, ID(f12)));
    if (!g || !f12) return;
    CHECK(g->GetCompletedValue() == 3 && f12->GetCompletedValue() == 3);
    OK(g->SetEventOnCompletion(5, e));
    CHECK(WaitForSingleObject(e, 50) == WAIT_TIMEOUT);
    OK(a.c4->Signal(f, 5));
    a.c->Flush();
    CHECK(WaitForSingleObject(e, 5000) == 0);
    CHECK(g->GetCompletedValue() == 5);
    OK(f12->Signal(9));
    CHECK(f->GetCompletedValue() == 9);
    // It stays while a handle is open.
    f.drop(), g.drop(), f12.drop();
    Sleep(1500);
    OK(b.d5->OpenSharedFence(h, ID(g)));
    if (g) CHECK(g->GetCompletedValue() == 9);
    CHECK(CloseHandle(h));
    // Direct3D 12's, by name.
    wchar_t name[64];
    swprintf(name, 64, L"Mast fence %lu", GetCurrentProcessId());
    for (int i = 0; i < 2; i++) {
        HANDLE second = nullptr, opened = nullptr;
        OK(twelve.d->CreateFence(20, D3D12_FENCE_FLAG_SHARED, ID(f12)));
        OK(twelve.d->CreateSharedHandle(f12, nullptr, GENERIC_ALL, name, &h));
        IS(twelve.d->CreateSharedHandle(f12, nullptr, GENERIC_ALL, name, &second), DXGI_ERROR_NAME_ALREADY_EXISTS);
        OK(twelve.d->OpenSharedHandleByName(name, GENERIC_ALL, &opened));
        OK(a.d5->OpenSharedFence(opened, ID(g)));
        if (g) CHECK(g->GetCompletedValue() == 20);
        CHECK(CloseHandle(opened) && CloseHandle(h));
        g.drop(), f12.drop();
    }
    P<ID3D11Texture2D> t;
    OK(a.texture(NT, t));
    OK(give(t, &h));
    IS(a.d5->OpenSharedFence(h, ID(g)), E_INVALIDARG);
    CloseHandle(h);
    CloseHandle(e);
}

static void both() {
    D11 a;
    D12 b;
    P<ID3D11Texture2D> t, back;
    P<ID3D12Resource> r, own;
    HANDLE h = nullptr;
    OK(a.texture(NT, t));
    OK(give(t, &h));
    a.fill(t, 0xFF102030);
    a.finish();
    OK(b.d->OpenSharedHandle(h, ID(r)));
    if (r) {
        CHECK(b.read(r) == 0xFF102030, "%x", b.read(r));
        b.clear(r, 1);
        CHECK(a.read(t) == 0xFF0000FF, "%x", a.read(t));
    }
    CloseHandle(h);
    OK(b.texture(D3D12_HEAP_FLAG_SHARED, own));
    b.clear(own, 1);
    OK(b.d->CreateSharedHandle(own, nullptr, GENERIC_ALL, nullptr, &h));
    OK(a.d5->OpenSharedResource1(h, ID(back)));
    if (back) CHECK(a.read(back) == 0xFF0000FF, "%x", a.read(back));
    back.drop(), own.drop();
    Sleep(1500);
    OK(a.d5->OpenSharedResource1(h, ID(back)));
    if (back) CHECK(a.read(back) == 0xFF0000FF, "%x", a.read(back));
    CHECK(CloseHandle(h));
    OK(b.texture(D3D12_HEAP_FLAG_SHARED, own, 0));
    OK(b.texture(D3D12_HEAP_FLAG_SHARED, own, 1, 3));
}

// An application's own shader caches.
static void sessions() {
    D12 a;
    P<ID3D12Device9> d;
    OK(d.of(a.d.p));
    if (!d) return;
    P<ID3D12ShaderCacheSession> one, two;
    D3D12_SHADER_CACHE_SESSION_DESC desc = {};
    desc.Identifier = { 0x3a5f0c11, 0x1234, 0x4c6d, { 1, 2, 3, 4, 5, 6, 7, 8 } };
    desc.Mode = D3D12_SHADER_CACHE_MODE_MEMORY;
    desc.Version = 1;
    char big[1000] = "value", back[1000] = {};
    UINT size = 0;
    IS(d->CreateShaderCacheSession(&desc, __uuidof(IUnknown), nullptr), S_FALSE);
    OK(d->CreateShaderCacheSession(&desc, ID(one)));
    if (!one) return;
    D3D12_SHADER_CACHE_SESSION_DESC is = one->GetDesc();
    CHECK(!memcmp(&is.Identifier, &desc.Identifier, 16) && is.Version == 1 && is.MaximumInMemoryCacheEntries == 128 && is.MaximumInMemoryCacheSizeBytes == 1024);
    IS(one->FindValue("key", 3, nullptr, &size), DXGI_ERROR_NOT_FOUND);
    OK(one->StoreValue("key", 3, big, 1000));
    IS(one->StoreValue("key", 3, big, 5), DXGI_ERROR_ALREADY_EXISTS);
    IS(one->StoreValue("other", 5, big, 100), DXGI_ERROR_CACHE_FULL);
    // The sessions of one identifier share what is stored, and of another version there is none meanwhile.
    OK(d->CreateShaderCacheSession(&desc, ID(two)));
    OK(two->FindValue("key", 3, nullptr, &size));
    CHECK(size == 1000);
    OK(two->FindValue("key", 3, back, &size));
    CHECK(!memcmp(big, back, 1000));
    desc.Version = 2;
    IS(d->CreateShaderCacheSession(&desc, ID(two)), DXGI_ERROR_ALREADY_EXISTS);
    one.drop(), two.drop();
    // A disk cache stays once its sessions are closed, until another version of it is asked for or it is to be deleted.
    desc.Mode = D3D12_SHADER_CACHE_MODE_DISK;
    for (int i = 0; i < 2; i++) {
        OK(d->CreateShaderCacheSession(&desc, ID(one)));
        OK(one->StoreValue("key", 3, big, 1000));
        OK(one->StoreValue("other", 5, big, 1000));
        one.drop();
        OK(d->CreateShaderCacheSession(&desc, ID(one)));
        OK(one->FindValue("other", 5, nullptr, &size));
        if (i) one->SetDeleteOnDestroy();
        one.drop();
        if (!i) desc.Version = 3;
        OK(d->CreateShaderCacheSession(&desc, ID(one)));
        IS(one->FindValue("other", 5, nullptr, &size), DXGI_ERROR_NOT_FOUND);
        one.drop();
    }
}

// The other process: what it is given is on its command line.
static int child(wchar_t **v) {
    HANDLE texture = (HANDLE)(intptr_t)_wtoi64(v[0]), fence = (HANDLE)(intptr_t)_wtoi64(v[1]), number = (HANDLE)(intptr_t)_wtoi64(v[2]);
    D11 a;
    D12 b;
    P<ID3D11Texture2D> t, u, n;
    P<ID3D11Fence> f;
    P<ID3D12Resource> r;
    P<IDXGIKeyedMutex> m;
    OK(a.d5->OpenSharedFence(fence, ID(f)));
    OK(a.d5->OpenSharedResource1(texture, ID(t)));
    OK(a.d->OpenSharedResource(number, ID(u)));
    OK(a.d5->OpenSharedResourceByName(v[3], ACCESS, ID(n)));
    OK(b.d->OpenSharedHandle(texture, ID(r)));
    if (!f || !t || !u || !n || !r) return 100 + wrong;
    CHECK(a.read(u) == 0xFF0A0B0C, "%x", a.read(u));
    CHECK(a.read(n) == 0xFF0D0E0F, "%x", a.read(n));
    OK(m.of(t.p));
    // The first process has the key and lets go of it later.
    DWORD from = GetTickCount();
    OK(m->AcquireSync(5, 10000));
    CHECK(a.read(t) == 0xFF010203, "%x", a.read(t));
    CHECK(b.read(r) == 0xFF010203, "%x", b.read(r));
    a.fill(t, 0xFF040506);
    OK(m->ReleaseSync(6));
    OK(a.c4->Signal(f, 77));
    a.c->Flush();
    a.finish();
    printf("the other process: %d wrong, after %lu ms\n", wrong, GetTickCount() - from);
    // It ends with the key in its hands.
    if (v[4] && *v[4] == 'k') { OK(m->AcquireSync(8, 10000)); fflush(stdout); TerminateProcess(GetCurrentProcess(), 0); }
    return wrong;
}
static void between() {
    D11 a;
    P<ID3D11Texture2D> t, u, n;
    P<ID3D11Fence> f;
    P<IDXGIResource> r;
    P<IDXGIKeyedMutex> m;
    SECURITY_ATTRIBUTES inherited = { sizeof inherited, nullptr, TRUE };
    HANDLE texture = nullptr, fence = nullptr, number = nullptr, named = nullptr, e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    wchar_t name[64], own[MAX_PATH], line[1024];
    swprintf(name, 64, L"Mast-between-%lu", GetCurrentProcessId());
    OK(a.texture(NT_KEYED, t));
    OK(a.texture(D3D11_RESOURCE_MISC_SHARED, u));
    OK(a.texture(NT, n));
    OK(m.of(t.p));
    if (!m) return;
    OK(m->AcquireSync(0, 0));
    OK(give(t, &texture, nullptr, &inherited));
    OK(give(n, &named, name));
    OK(r.of(u.p));
    OK(r->GetSharedHandle(&number));
    OK(a.d5->CreateFence(0, D3D11_FENCE_FLAG_SHARED, ID(f)));
    OK(f->CreateSharedHandle(&inherited, GENERIC_ALL, nullptr, &fence));
    DWORD flags = 0;
    CHECK(GetHandleInformation(texture, &flags) && (flags & HANDLE_FLAG_INHERIT));
    CHECK(GetHandleInformation(fence, &flags) && (flags & HANDLE_FLAG_INHERIT));
    a.fill(u, 0xFF0A0B0C);
    a.fill(n, 0xFF0D0E0F);
    a.finish();
    GetModuleFileNameW(nullptr, own, MAX_PATH);
    swprintf(line, 1024, L"\"%ls\" child %lld %lld %lld %ls k", own, (long long)(intptr_t)texture, (long long)(intptr_t)fence, (long long)(intptr_t)number, name);
    STARTUPINFOW s = { sizeof s };
    PROCESS_INFORMATION p = {};
    CHECK(CreateProcessW(own, line, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &s, &p));
    Sleep(3000);
    a.fill(t, 0xFF010203);
    OK(m->ReleaseSync(5));
    OK(f->SetEventOnCompletion(77, e));
    CHECK(WaitForSingleObject(e, 30000) == 0);
    OK(m->AcquireSync(6, 10000));
    CHECK(a.read(t) == 0xFF040506, "%x", a.read(t));
    OK(m->ReleaseSync(8));
    CHECK(WaitForSingleObject(p.hProcess, 30000) == 0);
    DWORD code = 99;
    CHECK(GetExitCodeProcess(p.hProcess, &code) && !code, "%lu", code);
    IS(m->AcquireSync(9, 5000), WAIT_ABANDONED);
    CloseHandle(p.hThread), CloseHandle(p.hProcess), CloseHandle(texture), CloseHandle(fence), CloseHandle(named), CloseHandle(e);
}

// A sandbox that lets no process give its things names.
static void refused() {
    within();
    keyed();
    fences();
    both();
}

static void late() {
    {
        D11 b;
        P<IDXGIDevice2> g;
        OK(g.of(b.d.p));
        P<ID3D11Texture2D> t;
        OK(b.texture(0, t));
        P<IDXGIResource> r;
        OK(r.of(t.p));
        IDXGIResource *one[] = { r };
        BOOL lost = 0x5A5A5A5A;
        OK(g->OfferResources(1, one, DXGI_OFFER_RESOURCE_PRIORITY_NORMAL));
        OK(g->ReclaimResources(1, one, &lost));
        CHECK(lost == FALSE, "%x", lost);
        OK(g->ReclaimResources(1, one, nullptr));
        for (int i = 0; i < 20; i++) { b.fill(t, i); b.finish(); }
        IS(g->EnqueueSetEvent(nullptr), E_INVALIDARG);
    }
    D11 a;
    P<ID3D11Texture2D> plain, shared, opened;
    P<IDXGIResource> first, r;
    HANDLE h = (HANDLE)1;
    OK(a.texture(0, plain));
    OK(first.of(plain.p));
    CHECK(first->GetSharedHandle(&h) != S_OK || !h);
    OK(a.texture(D3D11_RESOURCE_MISC_SHARED, shared));
    OK(r.of(shared.p));
    OK(r->GetSharedHandle(&h));
    OK(a.d->OpenSharedResource(h, ID(opened)));
}

int wmain(int n, wchar_t **v) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (n > 5 && !wcscmp(v[1], L"child")) return child(v + 2);
    const wchar_t *what = n > 1 ? v[1] : L"all";
    struct { const wchar_t *name; void (*run)(); } parts[] = { { L"answers", answers }, { L"older", older }, { L"within", within }, { L"keyed", keyed }, { L"fences", fences }, { L"both", both }, { L"sessions", sessions }, { L"between", between } };
    if (!wcscmp(what, L"refused")) refused();
    else if (!wcscmp(what, L"late")) late();
    else for (auto &p : parts) if (!wcscmp(what, L"all") || !wcscmp(what, p.name)) { int before = wrong; p.run(); if (wrong != before) printf("%ls: %d wrong\n", p.name, wrong - before); }
    printf("share, %d bits: %d of %d wrong\n", (int)sizeof(void *) * 8, wrong, asked);
    return wrong != 0;
}
