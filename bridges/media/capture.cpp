// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// DirectShow's capture graph builder, from Microsoft's documentation of ICaptureGraphBuilder2. Programs also use it to put
// together graphs that play files.
// Partial: there are no cameras and none of what writes files. No pin says that it belongs to a category, so nothing is found
// by one.
#include "filters.hpp"
#include <algorithm>

namespace {
constexpr HRESULT VFW_E_NOT_IN_GRAPH = hr(0x8004025F);

class Builder final : public Object<ICaptureGraphBuilder2> {
    std::mutex lock;
    Ref<IGraphBuilder> graph;
    Ref<IGraphBuilder> its(bool make) {
        std::lock_guard hold(lock);
        void *made = nullptr;
        if (!graph && make && !failed(make_graph(mbi::iid<IGraphBuilder>, { &made }))) graph = Ref<IGraphBuilder>(static_cast<IGraphBuilder *>(made));
        return graph;
    }
    static bool in(IGraphBuilder *g, IBaseFilter *f) {
        IEnumFilters *e = nullptr;
        if (failed(g->EnumFilters(&e)) || !e) return false;
        Ref<IEnumFilters> held(e);
        auto wanted = query<IUnknown>(f);
        for (;;) {
            IBaseFilter *one = nullptr;
            ULONG n = 0;
            if (e->Next(1, { &one }, { &n }) != S_OK || !one) return false;
            Ref<IBaseFilter> o(one);
            if (query<IUnknown>(o).get() == wanted.get()) return true;
        }
    }
    static bool gives(IPin *p, const GUID &major) {
        IEnumMediaTypes *e = nullptr;
        if (failed(p->EnumMediaTypes(&e)) || !e) return false;
        Ref<IEnumMediaTypes> held(e);
        for (;;) {
            void *t = nullptr;
            ULONG n = 0;
            if (e->Next(1, { &t }, { &n }) != S_OK || !t) return false;
            bool is = Type::at(t).major == major;
            free_type(t);
            if (is) return true;
        }
    }
    static bool matches(IPin *p, bool out, const GUID *category, const GUID *type, bool free) { return !category && is_out(p) == out && !(free && peer_of(p)) && (!type || gives(p, *type)); }

    // The free pins that sound or pictures leave through: the filter's own, or of what is behind it.
    static void open_ends(IBaseFilter *f, const GUID *type, std::vector<Ref<IPin>> &found, int depth = 0) {
        if (depth > 16) return;
        auto outs = pins_of(f, true);
        for (auto &p : outs) if (matches(p.get(), true, nullptr, type, true)) found.push_back(p);
        if (!found.empty()) return;
        for (auto &p : outs) if (auto to = peer_of(p.get())) if (auto next = filter_of(to.get())) open_ends(next.get(), type, found, depth + 1);
    }
    // To a filter's first free input that takes it.
    static HRESULT lead(IGraphBuilder *g, IPin *from, IBaseFilter *to) {
        HRESULT r = E_FAIL;
        for (auto &p : pins_of(to, false)) if (!peer_of(p.get()) && !failed(r = g->Connect(from, p.get()))) return S_OK;
        return r;
    }
    static HRESULT chain(IGraphBuilder *g, IPin *from, IBaseFilter *between, IBaseFilter *sink) {
        if (between) {
            if (HRESULT r = lead(g, from, between); failed(r)) return r;
            HRESULT r = E_FAIL;
            for (auto &p : pins_of(between, true)) if (!peer_of(p.get()) && !failed(r = chain(g, p.get(), nullptr, sink))) return r;
            // It wasn't connected before, and isn't left half connected.
            g->Disconnect(from);
            for (auto &p : pins_of(between, false)) if (auto o = peer_of(p.get()); o.get() == from) g->Disconnect(p.get());
            return r;
        }
        if (sink) return lead(g, from, sink);
        // The page's default renderers, one for a call: a second call takes a file's other stream.
        HRESULT r = E_FAIL;
        for (bool video : { true, false }) {
            void *made = nullptr;
            if (failed(video ? make_picture_renderer(CLSID_VideoRenderer, mbi::iid<IBaseFilter>, { &made }) : make_sound_renderer(mbi::iid<IBaseFilter>, { &made }))) continue;
            Ref<IBaseFilter> f(static_cast<IBaseFilter *>(made));
            if (failed(r = g->AddFilter(f.get(), { video ? u"Video Renderer" : u"DirectSound Renderer" }))) continue;
            if (!failed(r = lead(g, from, f.get()))) return S_OK;
            g->RemoveFilter(f.get());
        }
        return r;
    }
    using Seen = std::vector<Ref<IBaseFilter>>;
    static bool look(IBaseFilter *f, bool itself, bool down, bool up, const GUID &iid, mbi::any out, Seen &seen) {
        if (std::any_of(seen.begin(), seen.end(), [&](auto &s) { return s.get() == f; })) return false;
        seen.push_back(Ref<IBaseFilter>::share(f));
        if (itself) {
            if (!failed(f->QueryInterface(iid, out))) return true;
            for (bool way : { true, false }) for (auto &p : pins_of(f, way)) if (!failed(p->QueryInterface(iid, out))) return true;
        }
        for (bool way : { true, false }) if (way ? down : up) for (auto &p : pins_of(f, way)) {
            // What is only looked for behind a filter starts at its pins on that side.
            if (!itself && !failed(p->QueryInterface(iid, out))) return true;
            if (auto to = peer_of(p.get())) if (auto next = filter_of(to.get())) if (look(next.get(), true, way, !way, iid, out, seen)) return true;
        }
        return false;
    }
public:
    HRESULT SetFiltergraph(IGraphBuilder *g) override { if (!g) return E_POINTER; std::lock_guard hold(lock); if (graph) return E_UNEXPECTED; graph = Ref<IGraphBuilder>::share(g); return S_OK; }
    HRESULT GetFiltergraph(IGraphBuilder **out) override { if (!out) return E_POINTER; *out = its(false).give(); return *out ? S_OK : E_UNEXPECTED; }
    HRESULT SetOutputFileName(const GUID *type, mbi::wide file, IBaseFilter **out, IUnknown **sink) override {
        if (sink) *sink = nullptr;
        if (!type || !file || !out) return E_POINTER;
        *out = nullptr;
        return E_FAIL;                                  // no multiplexer
    }
    HRESULT FindInterface(const GUID *category, const GUID *, IBaseFilter *from, const GUID &iid, mbi::any out) override {
        if (!from || !out) return E_POINTER;
        *out = nullptr;
        Seen seen;
        bool up = category && *category == LOOK_UPSTREAM_ONLY, down = category && *category == LOOK_DOWNSTREAM_ONLY;
        // With a pin's category it is the filter, what is before it, and the pins of that category, of which there are none.
        return look(from, !up && !down, down || !category, up || !down, iid, out, seen) ? S_OK : E_NOINTERFACE;
    }
    HRESULT RenderStream(const GUID *category, const GUID *type, IUnknown *source, IBaseFilter *between, IBaseFilter *sink) override {
        if (!source) return E_POINTER;
        auto g = its(true);
        if (!g) return E_OUTOFMEMORY;
        auto pin = query<IPin>(source);
        auto filter = pin ? filter_of(pin.get()) : query<IBaseFilter>(source);
        if (!filter) return E_INVALIDARG;
        for (auto *f : { filter.get(), between, sink }) if (f && !in(g.get(), f)) return VFW_E_NOT_IN_GRAPH;
        std::vector<Ref<IPin>> from;
        if (pin) { if (matches(pin.get(), true, category, type, true)) from.push_back(pin); }
        else if (!category) open_ends(filter.get(), type, from);
        HRESULT r = E_FAIL;
        for (auto &p : from) if (!failed(r = chain(g.get(), p.get(), between, sink))) return r;
        return r;
    }
    HRESULT ControlStream(const GUID *category, const GUID *, IBaseFilter *, int64_t *, int64_t *, WORD, WORD) override { return category ? E_FAIL : E_POINTER; }     // no such pin
    HRESULT AllocCapFile(mbi::wide file, uint64_t) override { return file ? E_NOTIMPL : E_POINTER; }
    HRESULT CopyCaptureFile(mbi::wide from, mbi::wide to, int32_t, IUnknown *) override { return from && to ? E_NOTIMPL : E_POINTER; }
    HRESULT FindPin(IUnknown *source, int32_t direction, const GUID *category, const GUID *type, BOOL free, int32_t number, IPin **out) override {
        if (!source || !out) return E_POINTER;
        *out = nullptr;
        if (auto p = query<IPin>(source)) {
            if (!matches(p.get(), direction == 1, category, type, free)) return E_FAIL;
            *out = p.give();
            return S_OK;
        }
        auto f = query<IBaseFilter>(source);
        if (!f) return E_FAIL;
        for (auto &p : pins_of(f.get(), direction == 1)) if (matches(p.get(), direction == 1, category, type, free) && number-- == 0) { *out = Ref<IPin>(p).give(); return S_OK; }
        return E_FAIL;
    }
};
} // namespace

HRESULT make_capture_builder(const GUID &iid, mbi::any out) { return answer(new Builder, iid, out); }
