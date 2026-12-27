// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Device topologies, from Microsoft's documentation of devicetopology.h: what an endpoint is plugged into. An endpoint has one
// connector. The adapter behind it is the Mac's device: a connector on the endpoint's side, one on the program's, and nothing
// between them, for Core Audio shows no such controls. The volume is IAudioEndpointVolume's.
#include "wasapi.hpp"
#include "audio.hpp"
#include <CoreAudio/CoreAudio.h>

using audio::Device;

namespace {

constexpr GUID SPEAKER = mbi::guid_of("DFF21CE1-F70F-11D0-B917-00A0C9223196"), MICROPHONE = mbi::guid_of("DFF21BE1-F70F-11D0-B917-00A0C9223196"), AUDIO = mbi::guid_of("6994AD04-93EF-11D0-A3CC-00A0C9223196");
enum : int32_t { INTERNAL = 1, EXTERNAL = 2, SOFTWARE_IO = 3 };
void free_text(WCHAR *t) {
    static const mbi_addr free_it = program_function("ole32.dll", "CoTaskMemFree");
    uint64_t v[] = { reinterpret_cast<uint64_t>(t) };
    if (free_it) host->call_program(free_it, "vp", v);
}
HRESULT text(mbi::out<WCHAR *> out, const std::u16string &t) { if (!out) return E_POINTER; *out = task_text(t); return *out ? S_OK : E_OUTOFMEMORY; }

struct Place {
    Device d;
    bool adapter = false;
    UINT index = 0;                             // 0 the connector between the endpoint and the adapter, 1 the program's
    std::u16string device() const { return adapter ? adapter_id(d) : endpoint_id(d); }
    std::u16string id() const { return device() + u"/" + static_cast<char16_t>(u'0' + index); }
    // Whether sound leaves the device through it.
    bool outward() const { return adapter ? d.input == (index == 1) : d.input; }
};

class List final : public Object<IPartsList> {
    std::vector<Place> all;
public:
    explicit List(std::vector<Place> a) : all(std::move(a)) {}
    HRESULT GetCount(UINT *out) override { if (!out) return E_POINTER; *out = static_cast<UINT>(all.size()); return S_OK; }
    HRESULT GetPart(UINT i, IPart **out) override;
};
class Part final : public Object<IConnector, IPart> {
    Place p;
    HRESULT linked(bool forward, IPartsList **out) {
        if (!out) return E_POINTER;
        *out = nullptr;
        // Sound comes in at one connector and leaves at the other.
        if (!p.adapter || p.outward() == forward) return E_NOTFOUND;
        Place other = p;
        other.index = 1 - p.index;
        *out = new List({ other });
        return S_OK;
    }
    bool connected() const { return p.index == 0; }
    Place opposite() const { Place o = p; o.adapter = !p.adapter; return o; }
public:
    explicit Part(Place p) : p(std::move(p)) {}
    HRESULT GetType(int32_t *out) override { if (!out) return E_POINTER; *out = p.index ? SOFTWARE_IO : p.d.transport == kAudioDeviceTransportTypeBuiltIn ? INTERNAL : EXTERNAL; return S_OK; }
    HRESULT GetDataFlow(int32_t *out) override { if (!out) return E_POINTER; *out = p.outward(); return S_OK; }
    HRESULT ConnectTo(IConnector *to) override {
        if (!to) return E_POINTER;
        int32_t flow;
        HRESULT r = to->GetDataFlow(&flow);
        if (r < 0) return r;
        return flow == static_cast<int32_t>(p.outward()) ? E_INVALIDARG : hr(0x80070000 | 548);     // ERROR_DEVICE_ALREADY_ATTACHED
    }
    HRESULT Disconnect() override { return connected() ? hr(0x80070000 | 6009) : E_NOTFOUND; }       // ERROR_FILE_READ_ONLY: for good
    HRESULT IsConnected(BOOL *out) override { if (!out) return E_POINTER; *out = connected(); return S_OK; }
    HRESULT GetConnectedTo(IConnector **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (!connected()) return E_NOTFOUND;
        Device now;
        if (!audio::find_device(p.d.id, p.d.input, now)) return hr(0x80070003);                      // ERROR_PATH_NOT_FOUND
        *out = new Part(opposite());
        return S_OK;
    }
    HRESULT GetConnectorIdConnectedTo(mbi::out<WCHAR *> out) override { if (!out) return E_POINTER; *out = nullptr; return connected() ? text(out, opposite().id()) : E_NOTFOUND; }
    HRESULT GetDeviceIdConnectedTo(mbi::out<WCHAR *> out) override { if (!out) return E_POINTER; *out = nullptr; return connected() ? text(out, opposite().device()) : E_NOTFOUND; }
    HRESULT GetName(mbi::out<WCHAR *> out) override { return text(out, p.index ? u"Audio" : p.d.input ? u"Microphone" : u"Speakers"); }
    HRESULT GetLocalId(UINT *out) override { if (!out) return E_POINTER; *out = p.index; return S_OK; }
    HRESULT GetGlobalId(mbi::out<WCHAR *> out) override { return text(out, p.id()); }
    HRESULT GetPartType(int32_t *out) override { if (!out) return E_POINTER; *out = 0; return S_OK; }
    HRESULT GetSubType(GUID *out) override { if (!out) return E_POINTER; *out = p.index ? AUDIO : p.d.input ? MICROPHONE : SPEAKER; return S_OK; }
    HRESULT GetControlInterfaceCount(UINT *out) override { if (!out) return E_POINTER; *out = 0; return S_OK; }
    HRESULT GetControlInterface(UINT, IControlInterface **out) override { if (!out) return E_POINTER; *out = nullptr; return E_INVALIDARG; }
    HRESULT EnumPartsIncoming(IPartsList **out) override { return linked(false, out); }
    HRESULT EnumPartsOutgoing(IPartsList **out) override { return linked(true, out); }
    HRESULT GetTopologyObject(IDeviceTopology **out) override { if (!out) return E_POINTER; *out = make_topology(p.d, p.adapter); return S_OK; }
    HRESULT Activate(DWORD context, const GUID &, mbi::any out) override { if (!out) return E_POINTER; *out = nullptr; return context & 1 ? E_NOINTERFACE : E_INVALIDARG; }
    // No control can change.
    HRESULT RegisterControlChangeCallback(const GUID &, IControlChangeNotify *n) override { return n ? E_INVALIDARG : E_POINTER; }
    HRESULT UnregisterControlChangeCallback(IControlChangeNotify *n) override { return n ? E_NOTFOUND : E_INVALIDARG; }
};
HRESULT List::GetPart(UINT i, IPart **out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (i >= all.size()) return E_INVALIDARG;
    *out = new Part(all[i]);
    return S_OK;
}

class Topology final : public Object<IDeviceTopology> {
    Place p;
    UINT count() const { return p.adapter ? 2 : 1; }
    Place at(UINT i) const { Place q = p; q.index = i; return q; }
    // Which of these connectors one is, or -1.
    int place_of(IPart *part) const {
        for (UINT i = 0; i < count(); i++) {
            WCHAR *id = nullptr;
            if (part->GetGlobalId({ &id }) < 0 || !id) return -1;
            bool is = at(i).id() == id;
            free_text(id);
            if (is) return static_cast<int>(i);
        }
        return -1;
    }
public:
    explicit Topology(Place p) : p(std::move(p)) {}
    HRESULT GetConnectorCount(UINT *out) override { if (!out) return E_POINTER; *out = count(); return S_OK; }
    HRESULT GetConnector(UINT i, IConnector **out) override { if (!out) return E_POINTER; *out = nullptr; if (i >= count()) return E_INVALIDARG; *out = new Part(at(i)); return S_OK; }
    HRESULT GetSubunitCount(UINT *out) override { if (!out) return E_POINTER; *out = 0; return S_OK; }
    HRESULT GetSubunit(UINT, ISubunit **out) override { if (!out) return E_POINTER; *out = nullptr; return E_INVALIDARG; }
    HRESULT GetPartById(UINT id, IPart **out) override { if (!out) return E_POINTER; *out = nullptr; if (id >= count()) return E_INVALIDARG; *out = new Part(at(id)); return S_OK; }
    HRESULT GetDeviceId(mbi::out<WCHAR *> out) override { return text(out, p.device()); }
    HRESULT GetSignalPath(IPart *from, IPart *to, BOOL, IPartsList **out) override {
        if (!from || !to || !out) return E_POINTER;
        *out = nullptr;
        int a = place_of(from), b = place_of(to);
        if (a < 0 || b < 0 || a == b || !at(static_cast<UINT>(b)).outward()) return E_NOTFOUND;
        *out = new List({ at(static_cast<UINT>(b)), at(static_cast<UINT>(a)) });
        return S_OK;
    }
};

} // namespace

std::u16string adapter_id(const Device &d) { return u"{adapter}." + endpoint_id(d); }
IDeviceTopology *make_topology(const Device &d, bool adapter) { return new Topology({ d, adapter, 0 }); }
