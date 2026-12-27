// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// DXCore, from Microsoft's documentation of dxcore_interface.h: the adapters for programs that compute without DXGI. They are
// DXGI's, with what it says of them, so that a program that asks both hears the same. dxcore.dll forwards to mastdxc.dll, which is
// no DLL of Windows'.
#include "media.hpp"

struct LUID { DWORD low; int32_t high; };
MBI_FORWARD(IDXCoreAdapterFactory) MBI_FORWARD(IDXCoreAdapterList) MBI_FORWARD(IDXCoreAdapter)
struct IDXCoreAdapterFactory : IUnknown {
    virtual HRESULT CreateAdapterList(uint32_t count, const GUID *attributes, const GUID &iid, mbi::any out) = 0;
    virtual HRESULT GetAdapterByLuid(const LUID &luid, const GUID &iid, mbi::any out) = 0;
    virtual bool IsNotificationTypeSupported(uint32_t type) = 0;
    virtual HRESULT RegisterEventNotification(IUnknown *object, uint32_t type, const void *callback, void *context, uint32_t *cookie) = 0;
    virtual HRESULT UnregisterEventNotification(uint32_t cookie) = 0;
};
struct IDXCoreAdapterList : IUnknown {
    virtual HRESULT GetAdapter(uint32_t index, const GUID &iid, mbi::any out) = 0;
    virtual uint32_t GetAdapterCount() = 0;
    virtual bool IsStale() = 0;
    virtual HRESULT GetFactory(const GUID &iid, mbi::any out) = 0;
    virtual HRESULT Sort(uint32_t count, const uint32_t *preferences) = 0;
    virtual bool IsAdapterPreferenceSupported(uint32_t preference) = 0;
};
struct IDXCoreAdapter : IUnknown {
    virtual bool IsValid() = 0;
    virtual bool IsAttributeSupported(const GUID *attribute) = 0;
    virtual bool IsPropertySupported(uint32_t property) = 0;
    virtual HRESULT GetProperty(uint32_t property, size_t size, void *out) = 0;
    virtual HRESULT GetPropertySize(uint32_t property, Out<size_t> out) = 0;
    virtual bool IsQueryStateSupported(uint32_t state) = 0;
    virtual HRESULT QueryState(uint32_t state, size_t details_size, const void *details, size_t size, void *out) = 0;
    virtual bool IsSetStateSupported(uint32_t state) = 0;
    virtual HRESULT SetState(uint32_t state, size_t details_size, const void *details, size_t size, const void *in) = 0;
    virtual HRESULT GetFactory(const GUID &iid, mbi::any out) = 0;
};
MBI_INTERFACE(IDXCoreAdapterFactory, IUnknown, "78EE5945-C36E-4B13-A669-005DD11C0F06", CreateAdapterList, GetAdapterByLuid, IsNotificationTypeSupported, RegisterEventNotification, UnregisterEventNotification)
MBI_INTERFACE(IDXCoreAdapterList, IUnknown, "526C7776-40E9-459B-B711-F32AD76DFC28", GetAdapter, GetAdapterCount, IsStale, GetFactory, Sort, IsAdapterPreferenceSupported)
MBI_INTERFACE(IDXCoreAdapter, IUnknown, "F0DB4C7F-FE5A-42A2-BD62-F2A6CF6FC83E", IsValid, IsAttributeSupported, IsPropertySupported, GetProperty, GetPropertySize, IsQueryStateSupported, QueryState, IsSetStateSupported, SetState, GetFactory)

namespace {
constexpr HRESULT INVALID_CALL = hr(0x887A0001), UNSUPPORTED = hr(0x887A0004);
enum : uint32_t { INSTANCE_LUID, DRIVER_VERSION, DRIVER_DESCRIPTION, HARDWARE_ID, KMD_MODEL_VERSION, COMPUTE_PREEMPTION, GRAPHICS_PREEMPTION, DEDICATED_ADAPTER_MEMORY, DEDICATED_SYSTEM_MEMORY, SHARED_SYSTEM_MEMORY, ACG_COMPATIBLE,
    IS_HARDWARE, IS_INTEGRATED, IS_DETACHABLE, HARDWARE_ID_PARTS, PROPERTIES };

// An object of the program's DXGI, whose methods are called by their place. Its interfaces aren't described here: the graphics
// bridge does that, and who describes one first is believed.
class Raw {
    uint64_t at = 0;
public:
    Raw() = default;
    Raw(const Raw &) = delete;
    Raw(Raw &&r) noexcept : at(std::exchange(r.at, 0)) {}
    ~Raw() { if (at) call(2, "Ip"); }
    uint64_t *slot() { return &at; }
    explicit operator bool() const { return at != 0; }
    template <class... A> HRESULT call(size_t method, const char *types, A... a) const {
        const size_t each = host->narrow ? 4 : 8;
        uint64_t table = 0, f = 0, list[] = { at, argument(a)... };
        if (host->read(at, &table, each) != MBI_OK || host->read(table + method * each, &f, each) != MBI_OK) return E_FAIL;
        return static_cast<HRESULT>(host->call_program(f, types, list));
    }
};
constexpr GUID IDXGIFactory1_ = mbi::guid_of("770AAE78-F26F-4DBA-A829-253C83D1B387"), IDXGIDevice_ = mbi::guid_of("54EC77FA-1377-44E6-8C32-88FD5F44C84C"), IDXGIAdapter3_ = mbi::guid_of("645967A4-1392-4310-A798-8053CE3E93FD");
constexpr size_t ENUM_ADAPTERS1 = 12, GET_DESC1 = 10, CHECK_INTERFACE_SUPPORT = 9, QUERY_VIDEO_MEMORY_INFO = 14;

struct Facts {
    LUID luid{};
    std::string name;
    uint32_t vendor = 0, device = 0, subsystem = 0, revision = 0, flags = 0;
    uint64_t dedicated = 0, dedicated_system = 0, shared = 0, version = 0;
};
Raw adapter_of(uint32_t index) {
    Raw factory, adapter;
    uint64_t list[] = { argument(&IDXGIFactory1_), argument(factory.slot()) };
    if (!failed(static_cast<HRESULT>(call_module("dxgi.dll", "CreateDXGIFactory1", "iq{out:ptr}", list))) && factory) factory.call(ENUM_ADAPTERS1, "ipI{out:ptr}", index, adapter.slot());
    return adapter;
}
bool read(const Raw &adapter, Facts &f) {
    // DXGI_ADAPTER_DESC1, with three SIZE_Ts.
    Reachable d(320);
    if (d.empty() || failed(adapter.call(GET_DESC1, "ipp", d.data()))) return false;
    const uint8_t *p = d.data();
    std::u16string name(128, u'\0');
    memcpy(name.data(), p, 256);
    f.name = narrow(name.c_str());
    memcpy(&f.vendor, p + 256, 16);
    p += 272;
    const size_t each = host->narrow ? 4 : 8;
    for (auto *to : { &f.dedicated, &f.dedicated_system, &f.shared }) { memcpy(to, p, each); p += each; }
    memcpy(&f.luid, p, 8);
    memcpy(&f.flags, p + 8, 4);
    if (failed(adapter.call(CHECK_INTERFACE_SUPPORT, "ipqp", &IDXGIDevice_, d.data()))) f.version = 0; else memcpy(&f.version, d.data(), 8);
    return true;
}
// DXGI_QUERY_VIDEO_MEMORY_INFO: the budget, what is in use, what may be reserved, and what is.
HRESULT memory_of(const LUID *luid, uint32_t node, uint32_t group, uint64_t (&out)[4]) {
    for (uint32_t i = 0;; i++) {
        Raw a = adapter_of(i), three;
        Facts f;
        if (!a) return E_FAIL;
        if (luid && (!read(a, f) || memcmp(&f.luid, luid, 8))) continue;
        Reachable d(32);
        if (d.empty()) return E_OUTOFMEMORY;
        HRESULT r = a.call(0, "ipq{out:ptr}", &IDXGIAdapter3_, three.slot());
        if (!failed(r)) r = three.call(QUERY_VIDEO_MEMORY_INFO, "ipIIp", node, group, d.data());
        if (!failed(r)) memcpy(out, d.data(), 32);
        return r;
    }
}

HRESULT its_factory(const GUID &iid, mbi::any out);
class Adapter final : public Object<IDXCoreAdapter> {
public:
    const Facts f;
    explicit Adapter(Facts f) : f(std::move(f)) {}
    static bool has(const GUID &g) {
        // That it does Direct3D 11's and 12's graphics and 12's computing, and is a GPU.
        for (auto &one : { mbi::guid_of("8C47866B-7583-450D-F0F0-6BADA895AF4B"), mbi::guid_of("0C9ECE4D-2F6E-4F01-8C96-E89E331B47B1"), mbi::guid_of("248E2800-A793-4724-ABAA-23A6DE1BE090"), mbi::guid_of("B69EB219-3DED-4464-979F-A00BD4687006") }) if (g == one) return true;
        return false;
    }
    HRESULT property(uint32_t which, std::string &v) const {
        auto put = [&](auto... x) { (v.append(reinterpret_cast<const char *>(&x), sizeof x), ...); return S_OK; };
        switch (which) {
            case INSTANCE_LUID: return put(f.luid);
            case DRIVER_VERSION: return put(f.version);
            case DRIVER_DESCRIPTION: v = f.name; v += '\0'; return S_OK;
            case HARDWARE_ID: return put(f.vendor, f.device, f.subsystem, f.revision);
            case KMD_MODEL_VERSION: return put(uint32_t(3100));                             // as D3DKMTQueryAdapterInfo has it
            case DEDICATED_ADAPTER_MEMORY: return put(f.dedicated);
            case DEDICATED_SYSTEM_MEMORY: return put(f.dedicated_system);
            case SHARED_SYSTEM_MEMORY: return put(f.shared);
            case IS_HARDWARE: return put(!(f.flags & 2));                                   // DXGI_ADAPTER_FLAG_SOFTWARE
            case IS_INTEGRATED: case IS_DETACHABLE: return put(false);                      // as its ADAPTERTYPE says there
            case HARDWARE_ID_PARTS: return put(f.vendor, f.device, f.subsystem >> 16, f.subsystem & 0xFFFF, f.revision);
            default: return which < PROPERTIES ? UNSUPPORTED : INVALID_CALL;
        }
    }
    bool IsValid() override { return true; }
    bool IsAttributeSupported(const GUID *g) override { return g && has(*g); }
    bool IsPropertySupported(uint32_t which) override { std::string v; return property(which, v) == S_OK; }
    HRESULT GetProperty(uint32_t which, size_t size, void *out) override {
        if (!out) return E_POINTER;
        std::string v;
        HRESULT r = property(which, v);
        if (failed(r)) return r;
        if (size < v.size()) return E_INVALIDARG;
        memset(out, 0, size);
        memcpy(out, v.data(), v.size());
        return S_OK;
    }
    HRESULT GetPropertySize(uint32_t which, Out<size_t> out) override { if (!out) return E_POINTER; std::string v; HRESULT r = property(which, v); *out = v.size(); return r; }
    bool IsQueryStateSupported(uint32_t state) override { return state < 2; }
    HRESULT QueryState(uint32_t state, size_t details_size, const void *details, size_t size, void *out) override {
        if (state > 1) return state < 12 ? UNSUPPORTED : INVALID_CALL;
        if (!out || (state && !details)) return E_POINTER;
        if (size < (state ? 32 : 1) || (state && details_size < 8)) return E_INVALIDARG;
        memset(out, 0, size);
        if (!state) return S_OK;                        // no driver is being replaced
        uint32_t node[2];
        uint64_t m[4];
        memcpy(node, details, 8);
        HRESULT r = memory_of(&f.luid, node[0], node[1], m);
        if (!failed(r)) memcpy(out, m, 32);
        return r;
    }
    bool IsSetStateSupported(uint32_t) override { return false; }
    HRESULT SetState(uint32_t state, size_t, const void *, size_t, const void *in) override { return !in ? E_POINTER : state < 12 ? UNSUPPORTED : INVALID_CALL; }
    HRESULT GetFactory(const GUID &iid, mbi::any out) override { return its_factory(iid, out); }
};
// Programs compare adapters by their addresses, so there is one object for each, which stays.
std::vector<Ref<Adapter>> adapters() {
    static auto &lock = *new std::mutex;
    static auto &known = *new std::vector<Ref<Adapter>>;
    std::vector<Ref<Adapter>> now;
    for (uint32_t i = 0; i < 16; i++) {
        Facts f;
        Raw a = adapter_of(i);
        if (!a) break;
        if (!read(a, f)) continue;
        std::lock_guard hold(lock);
        auto at = std::find_if(known.begin(), known.end(), [&](auto &k) { return !memcmp(&k->f.luid, &f.luid, 8); });
        if (at == known.end()) at = known.insert(known.end(), Ref<Adapter>(new Adapter(std::move(f))));
        now.push_back(*at);
    }
    return now;
}

class List final : public Object<IDXCoreAdapterList> {
    std::vector<Ref<Adapter>> all;
public:
    explicit List(std::vector<Ref<Adapter>> a) : all(std::move(a)) {}
    HRESULT GetAdapter(uint32_t i, const GUID &iid, mbi::any out) override { if (!out) return E_POINTER; *out = nullptr; return i < all.size() ? all[i]->QueryInterface(iid, out) : E_INVALIDARG; }
    uint32_t GetAdapterCount() override { return static_cast<uint32_t>(all.size()); }
    bool IsStale() override { return false; }
    HRESULT GetFactory(const GUID &iid, mbi::any out) override { return its_factory(iid, out); }
    // DXGI's order is of the best first. The Mac's GPU is all there is.
    HRESULT Sort(uint32_t n, const uint32_t *p) override { return n && p ? S_OK : E_INVALIDARG; }
    bool IsAdapterPreferenceSupported(uint32_t p) override { return p < 3; }
};

class Factory_ final : public Object<IDXCoreAdapterFactory> {
    std::mutex lock;
    std::vector<uint32_t> cookies;
    uint32_t last = 0;
public:
    HRESULT CreateAdapterList(uint32_t n, const GUID *attributes, const GUID &iid, mbi::any out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (!n || !attributes) return E_INVALIDARG;
        bool all = std::all_of(attributes, attributes + n, [](auto &g) { return Adapter::has(g); });
        return answer(new List(all ? adapters() : std::vector<Ref<Adapter>>()), iid, out);
    }
    HRESULT GetAdapterByLuid(const LUID &luid, const GUID &iid, mbi::any out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        for (auto &a : adapters()) if (!memcmp(&a->f.luid, &luid, 8)) return a->QueryInterface(iid, out);
        return E_INVALIDARG;
    }
    // The Mac's GPU neither comes nor goes, so nobody is called: AdapterListStale and AdapterNoLongerValid. Changes of the memory's
    // budget aren't told.
    bool IsNotificationTypeSupported(uint32_t type) override { return type < 2; }
    HRESULT RegisterEventNotification(IUnknown *object, uint32_t type, const void *callback, void *, uint32_t *cookie) override {
        if (!cookie) return E_POINTER;
        *cookie = 0;
        if (!callback) return E_POINTER;
        if (type > 1) return INVALID_CALL;
        if (!object || !(type ? query<IUnknown>(query<IDXCoreAdapter>(object)) : query<IUnknown>(query<IDXCoreAdapterList>(object)))) return E_INVALIDARG;
        std::lock_guard hold(lock);
        cookies.push_back(*cookie = ++last);
        return S_OK;
    }
    HRESULT UnregisterEventNotification(uint32_t cookie) override { std::lock_guard hold(lock); return std::erase(cookies, cookie) ? S_OK : E_INVALIDARG; }
};
HRESULT its_factory(const GUID &iid, mbi::any out) {
    static auto &one = *new Ref<Factory_>(new Factory_);
    if (!out) return E_POINTER;
    *out = nullptr;
    return one->QueryInterface(iid, out);
}
HRESULT DXCoreCreateAdapterFactory(const GUID &iid, mbi::any out) { return its_factory(iid, out); }

// gdi32's, which has no other way to DXGI's numbers. D3DKMT_QUERYVIDEOMEMORYINFO is 56 bytes in both widths.
DWORD QueryVideoMemoryInfo(uint8_t *p) {
    constexpr DWORD INVALID_PARAMETER = 0xC000000D, HANDLE_ = 0x40000000;
    uint32_t adapter = 0, group = 0, node = 0;
    if (!p) return INVALID_PARAMETER;
    const size_t each = host->narrow ? 4 : 8;
    uint64_t process = 0, m[4];
    memcpy(&process, p, each);
    memcpy(&adapter, p + each, 4);
    memcpy(&group, p + each + 4, 4);
    memcpy(&node, p + 48, 4);
    if (adapter != HANDLE_ || group > 1 || node) return INVALID_PARAMETER;
    if (process && process != (host->narrow ? 0xFFFFFFFF : ~0ull)) return 0xC00000BB;       // of another process nothing is known
    if (failed(memory_of(nullptr, 0, group, m))) return 0xC00000BB;
    std::swap(m[2], m[3]);
    memcpy(p + 16, m, 32);
    return 0;
}
} // namespace

std::vector<mbi_interface> dxcore_interfaces() { return { mbi::interface<IDXCoreAdapterFactory>, mbi::interface<IDXCoreAdapterList>, mbi::interface<IDXCoreAdapter> }; }
extern const std::vector<mbi_export> dxcore_exports = { MBI_EXPORT(DXCoreCreateAdapterFactory, DXCoreCreateAdapterFactory), MBI_EXPORT(D3DKMTQueryVideoMemoryInfo, QueryVideoMemoryInfo) };
