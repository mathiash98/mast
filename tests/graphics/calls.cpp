// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// calls.cpp: what a Direct3D 11 context has after calls that repeat, unbind, clear, or come from elsewhere. Mast may keep a call from the
// engine that changes nothing, and may give it several at once (host/calls.c). A program must not be able to tell, but by the time it
// takes: this asks in all the ways that a program has. It opens no window.
#include <windows.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <stdio.h>

typedef ID3D11DeviceContext Context;
typedef ID3D11Buffer Buffer;
typedef ID3D11ShaderResourceView View;
static ID3D11Device *device;
static Context *context;
static int wrong, checks;
static const char *part = "";
static void check(bool right, const char *what, long long a = 0, long long b = 0) {
    checks++;
    if (right) return;
    if (++wrong < 40) printf("  wrong, %s: %s (%lld, %lld)\n", part, what, a, b), fflush(stdout);
}
static void must(HRESULT r, const char *what) { if (FAILED(r)) { printf("%s: %s failed: %lx\n", part, what, r); fflush(stdout); ExitProcess(2); } }
template <class T> static void drop(T *&o) { if (o) o->Release(); o = nullptr; }

static Buffer *buffer(UINT size, UINT bind, const void *data = nullptr, D3D11_USAGE usage = D3D11_USAGE_DEFAULT, UINT cpu = 0, UINT misc = 0, UINT stride = 0, ID3D11Device *of = nullptr) {
    D3D11_BUFFER_DESC d = { size, usage, bind, cpu, misc, stride };
    D3D11_SUBRESOURCE_DATA s = { data, 0, 0 };
    Buffer *b = nullptr;
    must((of ? of : device)->CreateBuffer(&d, data ? &s : nullptr, &b), "CreateBuffer");
    return b;
}
struct Picture { ID3D11Texture2D *texture; ID3D11RenderTargetView *target; View *view; ID3D11UnorderedAccessView *access; };
static Picture picture(UINT size, UINT bind = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS) {
    Picture p = {};
    D3D11_TEXTURE2D_DESC d = { size, size, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, bind, 0, 0 };
    must(device->CreateTexture2D(&d, nullptr, &p.texture), "CreateTexture2D");
    if (bind & D3D11_BIND_RENDER_TARGET) must(device->CreateRenderTargetView(p.texture, nullptr, &p.target), "CreateRenderTargetView");
    if (bind & D3D11_BIND_SHADER_RESOURCE) must(device->CreateShaderResourceView(p.texture, nullptr, &p.view), "CreateShaderResourceView");
    if (bind & D3D11_BIND_UNORDERED_ACCESS) must(device->CreateUnorderedAccessView(p.texture, nullptr, &p.access), "CreateUnorderedAccessView");
    return p;
}
static void drop(Picture &p) { drop(p.texture); drop(p.target); drop(p.view); drop(p.access); }

// The six kinds of shaders have the same calls.
typedef void (STDMETHODCALLTYPE Context::*SetViews)(UINT, UINT, View *const *);
typedef void (STDMETHODCALLTYPE Context::*GetViews)(UINT, UINT, View **);
typedef void (STDMETHODCALLTYPE Context::*SetBuffers)(UINT, UINT, Buffer *const *);
typedef void (STDMETHODCALLTYPE Context::*GetBuffers)(UINT, UINT, Buffer **);
typedef void (STDMETHODCALLTYPE Context::*SetSamplers)(UINT, UINT, ID3D11SamplerState *const *);
typedef void (STDMETHODCALLTYPE Context::*GetSamplers)(UINT, UINT, ID3D11SamplerState **);
struct Stage { const char *name; SetViews set_views; GetViews get_views; SetBuffers set_buffers; GetBuffers get_buffers; SetSamplers set_samplers; GetSamplers get_samplers; };
#define STAGE(S) { #S, &Context::S##SetShaderResources, &Context::S##GetShaderResources, &Context::S##SetConstantBuffers, &Context::S##GetConstantBuffers, &Context::S##SetSamplers, &Context::S##GetSamplers }
static const Stage stages[] = { STAGE(VS), STAGE(PS), STAGE(GS), STAGE(HS), STAGE(DS), STAGE(CS) };

// What the context has: the engine's word, and no reference is left of it.
template <class T, class Get> static T *has(Context *c, Get get, UINT slot) { T *o = nullptr; (c->*get)(slot, 1, &o); if (o) o->Release(); return o; }
static View *view_of(Context *c, const Stage &s, UINT slot) { return has<View>(c, s.get_views, slot); }
static Buffer *buffer_of(Context *c, const Stage &s, UINT slot) { return has<Buffer>(c, s.get_buffers, slot); }
static ID3D11SamplerState *sampler_of(Context *c, const Stage &s, UINT slot) { return has<ID3D11SamplerState>(c, s.get_samplers, slot); }

// Things that the parts share.
static ID3D11VertexShader *vertex, *vertex_too;
static ID3D11PixelShader *pixel, *pixel_too;
static ID3D11InputLayout *layout, *layout_too;
static ID3D11BlendState *blend, *blend_too;
static ID3D11DepthStencilState *depth, *depth_too;
static ID3D11RasterizerState *raster, *raster_too;
static ID3D11SamplerState *sampler, *sampler_too;
static const float corners[] = { -1, -1, -1, 1, 1, -1, 1, 1 };
static const char code[] =
    "cbuffer a : register(b0) { float4 move; } cbuffer c : register(b1) { float4 colour; }"
    "float4 vs(float2 at : AT) : SV_Position { return float4(at, 0, 1); }"
    "float4 vs2(float2 at : AT) : SV_Position { return float4(at, 0.5, 1); }"
    "float4 ps() : SV_Target { return colour; }"
    "float4 ps2() : SV_Target { return colour.bgra; }";
static void make_things() {
    ID3DBlob *b[4] = {};
    const char *names[] = { "vs", "vs2", "ps", "ps2" }, *kinds[] = { "vs_4_0", "vs_4_0", "ps_4_0", "ps_4_0" };
    for (int i = 0; i < 4; i++) must(D3DCompile(code, sizeof code - 1, nullptr, nullptr, nullptr, names[i], kinds[i], 0, 0, &b[i], nullptr), "D3DCompile");
    must(device->CreateVertexShader(b[0]->GetBufferPointer(), b[0]->GetBufferSize(), nullptr, &vertex), "CreateVertexShader");
    must(device->CreateVertexShader(b[1]->GetBufferPointer(), b[1]->GetBufferSize(), nullptr, &vertex_too), "CreateVertexShader");
    must(device->CreatePixelShader(b[2]->GetBufferPointer(), b[2]->GetBufferSize(), nullptr, &pixel), "CreatePixelShader");
    must(device->CreatePixelShader(b[3]->GetBufferPointer(), b[3]->GetBufferSize(), nullptr, &pixel_too), "CreatePixelShader");
    D3D11_INPUT_ELEMENT_DESC in = { "AT", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    must(device->CreateInputLayout(&in, 1, b[0]->GetBufferPointer(), b[0]->GetBufferSize(), &layout), "CreateInputLayout");
    in.InputSlot = 1;
    must(device->CreateInputLayout(&in, 1, b[0]->GetBufferPointer(), b[0]->GetBufferSize(), &layout_too), "CreateInputLayout");
    for (ID3DBlob *&x : b) drop(x);
    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0] = { TRUE, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 15 };
    must(device->CreateBlendState(&bd, &blend), "CreateBlendState");
    bd.RenderTarget[0].RenderTargetWriteMask = 7;
    must(device->CreateBlendState(&bd, &blend_too), "CreateBlendState");
    D3D11_DEPTH_STENCIL_DESC dd = {};
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    must(device->CreateDepthStencilState(&dd, &depth), "CreateDepthStencilState");
    dd.DepthFunc = D3D11_COMPARISON_LESS;
    must(device->CreateDepthStencilState(&dd, &depth_too), "CreateDepthStencilState");
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
    must(device->CreateRasterizerState(&rd, &raster), "CreateRasterizerState");
    rd.ScissorEnable = TRUE;
    must(device->CreateRasterizerState(&rd, &raster_too), "CreateRasterizerState");
    D3D11_SAMPLER_DESC sd = {};
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.ComparisonFunc = D3D11_COMPARISON_NEVER; sd.MaxLOD = 10;
    must(device->CreateSamplerState(&sd, &sampler), "CreateSamplerState");
    sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    must(device->CreateSamplerState(&sd, &sampler_too), "CreateSamplerState");
}
// The colours of a picture's pixels.
static bool colours(ID3D11Texture2D *of, UINT size, uint32_t *to) {
    D3D11_TEXTURE2D_DESC d;
    of->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D *copy = nullptr;
    D3D11_MAPPED_SUBRESOURCE m;
    must(device->CreateTexture2D(&d, nullptr, &copy), "CreateTexture2D");
    context->CopyResource(copy, of);
    must(context->Map(copy, 0, D3D11_MAP_READ, 0, &m), "Map");
    for (UINT y = 0; y < size; y++) memcpy(to + y * size, (char *)m.pData + y * m.RowPitch, 4 * size);
    context->Unmap(copy, 0);
    drop(copy);
    return true;
}
// A context that is ready to draw one square of the size of its viewport.
static void ready(Context *c, Buffer *square, ID3D11RenderTargetView *to, UINT size) {
    const UINT stride = 8, offset = 0;
    D3D11_VIEWPORT port = { 0, 0, (float)size, (float)size, 0, 1 };
    c->OMSetRenderTargets(1, &to, nullptr);
    c->OMSetBlendState(nullptr, nullptr, ~0u);
    c->OMSetDepthStencilState(nullptr, 0);
    c->RSSetState(raster);
    c->RSSetViewports(1, &port);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    c->IASetInputLayout(layout);
    c->IASetVertexBuffers(0, 1, &square, &stride, &offset);
    c->VSSetShader(vertex, nullptr, 0);
    c->PSSetShader(pixel, nullptr, 0);
}

static void identity() {
    Context *again = nullptr, *newer = nullptr;
    IUnknown *a = nullptr, *b = nullptr;
    device->GetImmediateContext(&again);
    check(again == context, "the immediate context is one object");
    must(context->QueryInterface(__uuidof(IUnknown), (void **)&a), "QueryInterface");
    must(again->QueryInterface(__uuidof(IUnknown), (void **)&b), "QueryInterface");
    check(a == b, "and has one IUnknown");
    must(context->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&newer), "ID3D11DeviceContext1");
    Buffer *x = buffer(16, D3D11_BIND_CONSTANT_BUFFER), *y = buffer(16, D3D11_BIND_CONSTANT_BUFFER);
    // Two names of one context.
    for (int i = 0; i < 6; i++) { context->VSSetConstantBuffers(3, 1, &x); newer->VSSetConstantBuffers(3, 1, &y); check(buffer_of(context, stages[0], 3) == y, "a newer interface's call counts for the older's"); }
    for (int i = 0; i < 6; i++) { newer->VSSetConstantBuffers(3, 1, &y); context->VSSetConstantBuffers(3, 1, &x); check(buffer_of(newer, stages[0], 3) == x, "and the other way"); }
    drop(newer); drop(a); drop(b); drop(again); drop(x); drop(y);
}
// Each setter with what it has already, with something else, and with the first again.
static void repeated(Context *c) {
    Buffer *b[4];
    Picture p[4];
    for (int i = 0; i < 4; i++) { b[i] = buffer(16 + 16 * i, D3D11_BIND_CONSTANT_BUFFER); p[i] = picture(4, D3D11_BIND_SHADER_RESOURCE); }
    for (const Stage &s : stages) {
        for (int round = 0; round < 3; round++) for (int k = 0; k < 4; k++) for (int again = 0; again < 4; again++) {
            View *views[] = { p[k].view, p[(k + 1) & 3].view, nullptr, p[k].view };
            Buffer *buffers[] = { b[k], nullptr, b[(k + 1) & 3], b[k] };
            ID3D11SamplerState *samplers[] = { k & 1 ? sampler : sampler_too, nullptr, sampler };
            (c->*s.set_views)(5, 4, views);
            (c->*s.set_buffers)(2, 4, buffers);
            (c->*s.set_samplers)(1, 3, samplers);
            if (again == 1) continue;
            for (UINT i = 0; i < 4; i++) check(view_of(c, s, 5 + i) == views[i] && buffer_of(c, s, 2 + i) == buffers[i], "views and buffers are what was set last", k, again);
            for (UINT i = 0; i < 3; i++) check(sampler_of(c, s, 1 + i) == samplers[i], "samplers are what was set last", k, again);
        }
        // One of several changes, and a part of them is set alone.
        View *three[] = { p[0].view, p[1].view, p[2].view }, *other = p[3].view, *none = nullptr;
        for (int i = 0; i < 4; i++) (c->*s.set_views)(0, 3, three);
        (c->*s.set_views)(1, 1, &other);
        for (int i = 0; i < 4; i++) (c->*s.set_views)(0, 1, three);
        check(view_of(c, s, 0) == three[0] && view_of(c, s, 1) == other && view_of(c, s, 2) == three[2], "one of three changed");
        for (int i = 0; i < 4; i++) (c->*s.set_views)(0, 3, three);
        check(view_of(c, s, 1) == three[1], "and is back");
        for (int i = 0; i < 4; i++) (c->*s.set_views)(127, 1, &other);
        check(view_of(c, s, 127) == other, "the last place");
        (c->*s.set_views)(127, 1, &none);
        check(!view_of(c, s, 127), "is empty again");
        (c->*s.set_views)(0, 0, three);
        check(view_of(c, s, 0) == three[0], "none set");
    }
    const UINT strides[] = { 8, 16 }, offsets[] = { 0, 32 };
    Buffer *v[] = { buffer(64, D3D11_BIND_VERTEX_BUFFER), buffer(80, D3D11_BIND_VERTEX_BUFFER) }, *x[] = { buffer(64, D3D11_BIND_INDEX_BUFFER), buffer(80, D3D11_BIND_INDEX_BUFFER) };
    for (int k = 0; k < 16; k++) for (int again = 0; again < 4; again++) {
        Buffer *vs[] = { v[k & 1], v[k >> 1 & 1] }, *got[2] = {}, *index = nullptr;
        UINT st[] = { strides[k >> 2 & 1], strides[k & 1] }, of[] = { offsets[k >> 3 & 1], offsets[k & 1] }, gs[2], go[2], at;
        DXGI_FORMAT f, want = k & 4 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT;
        c->IASetVertexBuffers(3, 2, vs, st, of);
        c->IASetIndexBuffer(x[k & 1], want, offsets[k >> 1 & 1]);
        if (again == 1) continue;
        c->IAGetVertexBuffers(3, 2, got, gs, go);
        c->IAGetIndexBuffer(&index, &f, &at);
        check(got[0] == vs[0] && got[1] == vs[1] && !memcmp(gs, st, 8) && !memcmp(go, of, 8), "vertex buffers with their strides and offsets", k, again);
        check(index == x[k & 1] && f == want && at == offsets[k >> 1 & 1], "the index buffer with its format and offset", k, again);
        drop(got[0]); drop(got[1]); drop(index);
    }
    for (int k = 0; k < 24; k++) for (int again = 0; again < 4; again++) {
        const float factors[3][4] = { { 1, 1, 1, 1 }, { 0.5f, 0.25f, 0, 1 }, { 0.5f, 0.25f, 0, 0.5f } }, *factor = k % 4 == 3 ? nullptr : factors[k % 4];
        const UINT mask = k & 4 ? ~0u : 1, ref = k / 6;
        D3D11_VIEWPORT ports[2] = { { 0, 0, (float)(1 + k % 3), 4, 0, 1 }, { 1, 1, 2, 2, 0, k & 1 ? 0.5f : 1.f } }, got_ports[16];
        D3D11_RECT rects[2] = { { 0, 0, 1 + k % 3, 4 }, { 0, k & 1, 4, 4 } }, got_rects[16];
        D3D11_PRIMITIVE_TOPOLOGY topology = k & 1 ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP : k & 2 ? D3D11_PRIMITIVE_TOPOLOGY_LINELIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, got_topology;
        c->OMSetBlendState(k & 8 ? blend : k & 1 ? blend_too : nullptr, factor, mask);
        c->OMSetDepthStencilState(k & 2 ? depth : k & 1 ? depth_too : nullptr, ref);
        c->RSSetState(k & 2 ? raster : k & 1 ? raster_too : nullptr);
        c->RSSetViewports(1 + (k >> 2 & 1), ports);
        c->RSSetScissorRects(1 + (k >> 2 & 1), rects);
        c->IASetPrimitiveTopology(topology);
        c->IASetInputLayout(k & 2 ? layout : k & 1 ? layout_too : nullptr);
        c->VSSetShader(k & 2 ? vertex : k & 1 ? vertex_too : nullptr, nullptr, 0);
        c->PSSetShader(k & 2 ? pixel : k & 1 ? pixel_too : nullptr, nullptr, 0);
        if (again == 1) continue;
        ID3D11BlendState *gb = nullptr; ID3D11DepthStencilState *gd = nullptr; ID3D11RasterizerState *gr = nullptr; ID3D11InputLayout *gl = nullptr; ID3D11VertexShader *gv = nullptr; ID3D11PixelShader *gp = nullptr;
        float gf[4]; UINT gm, gn, np = 16, nr = 16;
        c->OMGetBlendState(&gb, gf, &gm); c->OMGetDepthStencilState(&gd, &gn); c->RSGetState(&gr); c->RSGetViewports(&np, got_ports); c->RSGetScissorRects(&nr, got_rects);
        c->IAGetPrimitiveTopology(&got_topology); c->IAGetInputLayout(&gl); c->VSGetShader(&gv, nullptr, nullptr); c->PSGetShader(&gp, nullptr, nullptr);
        check(gb == (k & 8 ? blend : k & 1 ? blend_too : nullptr) && !memcmp(gf, factor ? factor : factors[0], 16) && gm == mask, "the blend state", k, again);
        check(gd == (k & 2 ? depth : k & 1 ? depth_too : nullptr) && gn == ref, "the depth state", k, again);
        check(gr == (k & 2 ? raster : k & 1 ? raster_too : nullptr), "the rasterizer's state", k, again);
        check(np == 1u + (k >> 2 & 1) && !memcmp(got_ports, ports, np * sizeof *ports), "viewports", k, np);
        check(nr == 1u + (k >> 2 & 1) && !memcmp(got_rects, rects, nr * sizeof *rects), "scissor rectangles", k, nr);
        check(got_topology == topology && gl == (k & 2 ? layout : k & 1 ? layout_too : nullptr), "the topology and the layout", k, again);
        check(gv == (k & 2 ? vertex : k & 1 ? vertex_too : nullptr) && gp == (k & 2 ? pixel : k & 1 ? pixel_too : nullptr), "the shaders", k, again);
        drop(gb); drop(gd); drop(gr); drop(gl); drop(gv); drop(gp);
    }
    c->ClearState();
    for (int i = 0; i < 4; i++) { drop(b[i]); drop(p[i]); }
    drop(v[0]); drop(v[1]); drop(x[0]); drop(x[1]);
}
// Outputs take a resource away from the inputs, and an input that is an output can't be set.
static void hazards() {
    Picture a = picture(4), b = picture(4);
    ID3D11RenderTargetView *no_target = nullptr;
    ID3D11UnorderedAccessView *no_access = nullptr;
    for (const Stage &s : stages) for (int round = 0; round < 3; round++) {
        for (int i = 0; i < 4; i++) (context->*s.set_views)(2, 1, &a.view);
        check(view_of(context, s, 2) == a.view, "a view is there");
        context->OMSetRenderTargets(1, &a.target, nullptr);
        check(!view_of(context, s, 2), "OMSetRenderTargets takes the view away", &s - stages);
        for (int i = 0; i < 3; i++) (context->*s.set_views)(2, 1, &a.view);
        check(!view_of(context, s, 2), "and it can't be set while it is drawn to");
        context->OMSetRenderTargets(1, &b.target, nullptr);
        (context->*s.set_views)(2, 1, &a.view);
        check(view_of(context, s, 2) == a.view, "after another target the same call sets it");
        for (int i = 0; i < 3; i++) (context->*s.set_views)(2, 1, &a.view);
        context->OMSetRenderTargetsAndUnorderedAccessViews(1, &a.target, nullptr, 1, 0, nullptr, nullptr);
        check(!view_of(context, s, 2), "OMSetRenderTargetsAndUnorderedAccessViews takes the view away");
        context->OMSetRenderTargets(1, &no_target, nullptr);
        (context->*s.set_views)(2, 1, &a.view);
        check(view_of(context, s, 2) == a.view, "without a target the same call sets it");
    }
    const Stage &cs = stages[5], &ps = stages[1];
    for (int round = 0; round < 3; round++) {
        for (int i = 0; i < 4; i++) (context->*cs.set_views)(1, 1, &a.view), (context->*ps.set_views)(1, 1, &b.view);
        context->CSSetUnorderedAccessViews(0, 1, &a.access, nullptr);
        check(!view_of(context, cs, 1), "CSSetUnorderedAccessViews takes the view away");
        check(view_of(context, ps, 1) == b.view, "and leaves another's");
        for (int i = 0; i < 3; i++) (context->*cs.set_views)(1, 1, &a.view);
        check(!view_of(context, cs, 1), "and it can't be set meanwhile");
        context->CSSetUnorderedAccessViews(0, 1, &no_access, nullptr);
        (context->*cs.set_views)(1, 1, &a.view);
        check(view_of(context, cs, 1) == a.view, "afterwards the same call sets it");
    }
    // A buffer that the stream output writes to.
    Buffer *both = buffer(256, D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_STREAM_OUTPUT), *got = nullptr, *none = nullptr;
    const UINT stride = 8, offset = 0;
    UINT s, o;
    for (int round = 0; round < 3; round++) {
        for (int i = 0; i < 4; i++) context->IASetVertexBuffers(0, 1, &both, &stride, &offset);
        context->SOSetTargets(1, &both, &offset);
        context->IAGetVertexBuffers(0, 1, &got, &s, &o);
        check(!got, "SOSetTargets takes the vertex buffer away");
        drop(got);
        context->SOSetTargets(1, &none, &offset);
        context->IASetVertexBuffers(0, 1, &both, &stride, &offset);
        context->IAGetVertexBuffers(0, 1, &got, &s, &o);
        check(got == both, "afterwards the same call sets it");
        drop(got);
    }
    context->ClearState();
    drop(both); drop(a); drop(b);
}
static void cleared() {
    Buffer *b = buffer(16, D3D11_BIND_CONSTANT_BUFFER), *other = buffer(32, D3D11_BIND_CONSTANT_BUFFER);
    Picture p = picture(4), q = picture(4);
    D3D11_PRIMITIVE_TOPOLOGY t;
    auto set = [&](Context *c) {
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
        c->OMSetBlendState(blend, nullptr, 3);
        for (const Stage &s : stages) { (c->*s.set_buffers)(1, 1, &b); (c->*s.set_views)(1, 1, &p.view); (c->*s.set_samplers)(1, 1, &sampler); }
    };
    auto is = [&](Context *c, bool there, const char *what) {
        ID3D11BlendState *gb = nullptr;
        float f[4];
        UINT m;
        c->IAGetPrimitiveTopology(&t);
        c->OMGetBlendState(&gb, f, &m);
        check(t == (there ? D3D11_PRIMITIVE_TOPOLOGY_LINELIST : D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED), what, t);
        check(gb == (there ? blend : nullptr) && m == (there ? 3 : ~0u), what, m);
        drop(gb);
        for (const Stage &s : stages) {
            check(buffer_of(c, s, 1) == (there ? b : nullptr), what);
            check(view_of(c, s, 1) == (there ? p.view : nullptr), what);
            check(sampler_of(c, s, 1) == (there ? sampler : nullptr), what);
        }
    };
    Context *deferred = nullptr;
    must(device->CreateDeferredContext(0, &deferred), "CreateDeferredContext");
    repeated(deferred);
    ID3D11DeviceContext1 *one = nullptr;
    must(context->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&one), "ID3D11DeviceContext1");
    ID3D11Device1 *device1 = nullptr;
    must(device->QueryInterface(__uuidof(ID3D11Device1), (void **)&device1), "ID3D11Device1");
    ID3DDeviceContextState *mine = nullptr, *before = nullptr, *after = nullptr;
    D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
    HRESULT swaps = device1->CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device), nullptr, &mine);
    for (int round = 0; round < 3; round++) {
        for (int i = 0; i < 4; i++) set(context);
        is(context, true, "all is set");
        context->ClearState();
        is(context, false, "nothing is left after ClearState");
        set(context);
        is(context, true, "the same calls set it after ClearState");
        for (int i = 0; i < 4; i++) set(context);
        // A list of another context's, with the state put back afterwards and without.
        for (int keeps = 0; keeps < 2; keeps++) {
            ID3D11CommandList *list = nullptr;
            for (int i = 0; i < 3; i++) for (const Stage &s : stages) (deferred->*s.set_buffers)(1, 1, &other);
            check(buffer_of(deferred, stages[0], 1) == other && buffer_of(context, stages[0], 1) == b, "each context has its own");
            deferred->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            must(deferred->FinishCommandList(FALSE, &list), "FinishCommandList");
            is(deferred, false, "nothing is left after FinishCommandList");
            for (const Stage &s : stages) (deferred->*s.set_buffers)(1, 1, &other);
            check(buffer_of(deferred, stages[1], 1) == other, "the same call sets it after FinishCommandList");
            deferred->ClearState();
            for (int i = 0; i < 4; i++) set(context);
            context->ExecuteCommandList(list, keeps);
            is(context, keeps, keeps ? "ExecuteCommandList puts the state back" : "nothing is left after ExecuteCommandList");
            set(context);
            is(context, true, "the same calls set it after ExecuteCommandList");
            drop(list);
        }
        if (SUCCEEDED(swaps)) {
            for (int i = 0; i < 4; i++) set(context);
            one->SwapDeviceContextState(mine, &before);
            is(context, false, "another state has nothing yet");
            for (int i = 0; i < 4; i++) for (const Stage &s : stages) (context->*s.set_buffers)(1, 1, &other);
            one->SwapDeviceContextState(before, &after);
            is(context, true, "the first state is back");
            set(context);
            is(context, true, "and stays");
            one->SwapDeviceContextState(mine, nullptr);
            check(buffer_of(context, stages[0], 1) == other, "the other has what was set there");
            context->ClearState();
            one->SwapDeviceContextState(before, nullptr);
            drop(before); drop(after);
        }
        context->ClearState();
    }
    // The newer calls set the same places, with a part of the buffer.
    Buffer *large = buffer(4096, D3D11_BIND_CONSTANT_BUFFER);
    D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
    if (SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof options)) && options.ConstantBufferOffsetting)
        for (int round = 0; round < 3; round++) {
            UINT first = 16, count = 16, f = 99, n = 99;
            Buffer *got = nullptr;
            for (int i = 0; i < 4; i++) one->PSSetConstantBuffers(4, 1, &large);
            for (int i = 0; i < 3; i++) one->PSSetConstantBuffers1(4, 1, &large, &first, &count);
            one->PSGetConstantBuffers1(4, 1, &got, &f, &n);
            check(got == large && f == 16 && n == 16, "a part of a buffer is set", f, n);
            drop(got);
            one->PSSetConstantBuffers(4, 1, &large);
            one->PSGetConstantBuffers1(4, 1, &got, &f, &n);
            check(got == large && f == 0 && n >= 256, "and all of it by the older call", f, n);
            drop(got);
        }
    context->ClearState();
    drop(large); drop(mine); drop(device1); drop(one); drop(deferred); drop(p); drop(q); drop(b); drop(other);
}

// A program's own function in the table, as an overlay has it: it sees every call, also those that change nothing.
template <class F> struct Hook {
    void **at; F before;
    Hook(void *object, int slot, F mine) {
        at = *(void ***)object + slot;
        DWORD was, x;
        check(VirtualProtect(at, sizeof *at, PAGE_EXECUTE_READWRITE, &was), "a table can be made writable");
        before = (F)*at;
        *at = (void *)mine;
        VirtualProtect(at, sizeof *at, was, &x);
    }
    ~Hook() { DWORD was, x; VirtualProtect(at, sizeof *at, PAGE_EXECUTE_READWRITE, &was); *at = (void *)before; VirtualProtect(at, sizeof *at, was, &x); }
};
typedef void (STDMETHODCALLTYPE *PutBuffers)(Context *, UINT, UINT, Buffer *const *);
typedef void (STDMETHODCALLTYPE *PutTopology)(Context *, D3D11_PRIMITIVE_TOPOLOGY);
typedef void (STDMETHODCALLTYPE *PutDraw)(Context *, UINT, UINT);
static PutBuffers next_buffers;
static PutTopology next_topology;
static PutDraw next_draw;
static int hooked[3];
static Buffer *instead;
static void STDMETHODCALLTYPE my_buffers(Context *c, UINT s, UINT n, Buffer *const *b) { hooked[0]++; next_buffers(c, s, n, instead ? &instead : b); }
static void STDMETHODCALLTYPE my_topology(Context *c, D3D11_PRIMITIVE_TOPOLOGY t) { hooked[1]++; next_topology(c, t); }
static void STDMETHODCALLTYPE my_draw(Context *c, UINT n, UINT s) { hooked[2]++; next_draw(c, n, s); }
static void hooks() {
    // The places in the table: IUnknown has 3, ID3D11DeviceChild 4, and then the methods of ID3D11DeviceContext in the order of its page.
    enum { VS_SET_BUFFERS = 7, DRAW = 13, SET_TOPOLOGY = 24 };
    Buffer *a = buffer(16, D3D11_BIND_CONSTANT_BUFFER), *b = buffer(16, D3D11_BIND_CONSTANT_BUFFER);
    for (int round = 0; round < 2; round++) {
        for (int i = 0; i < 4; i++) { context->VSSetConstantBuffers(0, 1, &a); context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); }
        {
            Hook<PutBuffers> one(context, VS_SET_BUFFERS, my_buffers);
            next_buffers = one.before;
            Hook<PutTopology> two(context, SET_TOPOLOGY, my_topology);
            next_topology = two.before;
            Hook<PutDraw> three(context, DRAW, my_draw);
            next_draw = three.before;
            memset(hooked, 0, sizeof hooked);
            for (int i = 0; i < 10; i++) { context->VSSetConstantBuffers(0, 1, &a); context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); context->Draw(0, 0); }
            check(hooked[0] == 10 && hooked[1] == 10 && hooked[2] == 10, "a hook sees every call", hooked[0], hooked[1]);
            check(buffer_of(context, stages[0], 0) == a, "and what it passes on arrives");
            instead = b;
            for (int i = 0; i < 4; i++) context->VSSetConstantBuffers(0, 1, &a);
            check(buffer_of(context, stages[0], 0) == b, "also if it is another object");
            instead = nullptr;
        }
        context->VSSetConstantBuffers(0, 1, &a);
        check(buffer_of(context, stages[0], 0) == a && hooked[0] == 14, "without the hook the call goes on", hooked[0]);
    }
    context->ClearState();
    drop(a); drop(b);
}

// Objects that go right after they were set, whose addresses the next ones may have.
static void lifetimes() {
    int again = 0;
    void *seen[64] = {};
    for (int i = 0; i < 600; i++) {
        Buffer *b = buffer(16 + 16 * (i % 200), D3D11_BIND_CONSTANT_BUFFER), *got = nullptr;
        for (void *s : seen) again += s == b;
        seen[i & 63] = b;
        for (int k = 0; k <= i % 4; k++) context->VSSetConstantBuffers(0, 1, &b);
        b->Release();
        context->VSGetConstantBuffers(0, 1, &got);
        D3D11_BUFFER_DESC d = {};
        if (got) got->GetDesc(&d);
        check(got && d.ByteWidth == 16u + 16 * (i % 200), "a buffer that the program let go of is still bound", d.ByteWidth, i);
        drop(got);
        Buffer *none = nullptr;
        if (i % 3 == 0) context->VSSetConstantBuffers(0, 1, &none);
        if (i % 7 == 0) context->ClearState();
        if (i % 50 == 0) context->Flush();
    }
    for (int i = 0; i < 300; i++) {
        Picture p = picture(1 + i % 16, D3D11_BIND_SHADER_RESOURCE);
        View *got = nullptr;
        for (int k = 0; k <= i % 3; k++) context->PSSetShaderResources(0, 1, &p.view);
        drop(p);
        context->PSGetShaderResources(0, 1, &got);
        ID3D11Resource *r = nullptr;
        D3D11_TEXTURE2D_DESC d = {};
        if (got) { got->GetResource(&r); ((ID3D11Texture2D *)r)->GetDesc(&d); r->Release(); }
        check(got && d.Width == 1u + i % 16, "a view that the program let go of is still bound", d.Width, i);
        drop(got);
    }
    context->ClearState();
    context->Flush();
    printf("  (%d of 600 buffers had the address of another before)\n", again);
}
// The program's own object, which an engine keeps for it: its Release is the program's code, in the middle of a call.
struct Own : IUnknown {
    LONG count = 1;
    int *gone;
    Buffer *then;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override { if (iid == __uuidof(IUnknown)) { *out = this; AddRef(); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&count); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG n = InterlockedDecrement(&count);
        if (!n) { ++*gone; if (then) { context->GSSetConstantBuffers(0, 1, &then); context->GSSetConstantBuffers(0, 1, &then); context->Draw(0, 0); } }
        return n;
    }
};
static const GUID of_ours = { 0x3a1f7b52, 0x11d4, 0x4c1e, { 1, 2, 3, 4, 5, 6, 7, 8 } };
static void private_data() {
    int gone = 0;
    Buffer *then = buffer(16, D3D11_BIND_CONSTANT_BUFFER), *none = nullptr;
    static Own own[40];
    for (int i = 0; i < 40; i++) {
        Buffer *b = buffer(16, D3D11_BIND_CONSTANT_BUFFER), *got = nullptr;
        own[i].gone = &gone;
        own[i].then = nullptr;
        must(b->SetPrivateDataInterface(of_ours, &own[i]), "SetPrivateDataInterface");
        own[i].Release();
        for (int k = 0; k <= i % 3; k++) context->VSSetConstantBuffers(0, 1, &b);
        context->Draw(0, 0);
        b->Release();
        context->VSGetConstantBuffers(0, 1, &got);
        check(own[i].count >= 1 && got == b, "a bound buffer keeps the program's object", i, own[i].count);
        // By another object in its place the program's code runs in the call.
        own[i].then = then;
        context->GSSetConstantBuffers(0, 1, &none);
        int had = gone;
        must(got->SetPrivateData(of_ours, 0, nullptr), "SetPrivateData");
        check(gone == had + 1, "the program hears that its object goes", gone, had);
        if (gone > had) check(buffer_of(context, stages[2], 0) == then, "and what it does with the context meanwhile counts");
        drop(got);
    }
    context->ClearState();
    drop(then);
}

// The order of all that draws, one pixel for each draw.
enum { SIDE = 32 };
static uint32_t colour_of(int i) { return 0xFF000000 | (uint32_t)(i * 37 & 0xFF) << 16 | (uint32_t)(i * 11 & 0xFF) << 8 | (uint32_t)(i & 0xFF); }
static void colour_to(int i, float *to) { uint32_t c = colour_of(i); for (int k = 0; k < 4; k++) to[k] = (float)(c >> 8 * k & 0xFF) / 255; }
static void order() {
    Picture p = picture(SIDE);
    Buffer *square = buffer(sizeof corners, D3D11_BIND_VERTEX_BUFFER, corners), *moving = buffer(16, D3D11_BIND_CONSTANT_BUFFER, nullptr, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE), *plain = buffer(16, D3D11_BIND_CONSTANT_BUFFER);
    static uint32_t got[SIDE * SIDE];
    ID3D11Query *seen = nullptr;
    D3D11_QUERY_DESC qd = { D3D11_QUERY_OCCLUSION, 0 };
    must(device->CreateQuery(&qd, &seen), "CreateQuery");
    for (int way = 0; way < 5; way++) {
        const float black[4] = { 0, 0, 0, 1 };
        ready(context, square, p.target, SIDE);
        context->ClearRenderTargetView(p.target, black);
        Buffer *kept[8] = {};
        for (int i = 0; i < SIDE * SIDE; i++) {
            float c[4];
            colour_to(i, c);
            D3D11_VIEWPORT port = { (float)(i % SIDE), (float)(i / SIDE), 1, 1, 0, 1 };
            D3D11_MAPPED_SUBRESOURCE m;
            if (way == 0) {             // a buffer that is mapped for each
                must(context->Map(moving, 0, D3D11_MAP_WRITE_DISCARD, 0, &m), "Map");
                memcpy(m.pData, c, 16);
                context->Unmap(moving, 0);
                context->PSSetConstantBuffers(1, 1, &moving);
            } else if (way == 1) {      // one that is written to by the context
                context->UpdateSubresource(plain, 0, nullptr, c, 0, 0);
                context->PSSetConstantBuffers(1, 1, &plain);
            } else if (way == 2) {      // one of its own, let go of at once
                Buffer *b = buffer(16, D3D11_BIND_CONSTANT_BUFFER, c);
                context->PSSetConstantBuffers(1, 1, &b);
                b->Release();
            } else if (way == 3) {      // eight in turn, whose contents are copied there
                Buffer *&b = kept[i & 7];
                if (!b) b = buffer(16, D3D11_BIND_CONSTANT_BUFFER);
                Buffer *from = buffer(16, D3D11_BIND_CONSTANT_BUFFER, c);
                context->CopyResource(b, from);
                drop(from);
                context->PSSetConstantBuffers(1, 1, &b);
            } else {                    // the blend factor, and white
                float white[4] = { 1, 1, 1, c[3] };
                if (!i) { context->UpdateSubresource(plain, 0, nullptr, white, 0, 0); context->PSSetConstantBuffers(1, 1, &plain); }
                context->OMSetBlendState(blend, c, ~0u);
            }
            // A square that the next one covers comes first at some.
            context->RSSetViewports(1, &port);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            if (i % 5 == 0) { context->PSSetShader(pixel_too, nullptr, 0); context->Draw(4, 0); context->PSSetShader(pixel, nullptr, 0); }
            if (i % 3) context->Draw(4, 0); else context->DrawInstanced(4, 1, 0, 0);
        }
        colours(p.texture, SIDE, got);
        int bad = 0, first = -1;
        for (int i = 0; i < SIDE * SIDE; i++) {
            int off = 0;
            for (int k = 0; k < 4; k++) { int d = (int)(got[i] >> 8 * k & 0xFF) - (int)(colour_of(i) >> 8 * k & 0xFF); if (d < -1 || d > 1) off = 1; }
            if (off && !bad++) first = i;
        }
        check(!bad, "each draw has its own colour", way, bad ? bad * 10000ll + first : 0);
        for (Buffer *&b : kept) drop(b);
    }
    // A clear between two draws, and a count of the pixels between two marks.
    const float red[4] = { 1, 0, 0, 1 };
    float c[4];
    colour_to(77, c);
    for (int i = 0; i < 20; i++) {
        UINT64 n = 0;
        ready(context, square, p.target, SIDE);
        context->UpdateSubresource(plain, 0, nullptr, c, 0, 0);
        context->PSSetConstantBuffers(1, 1, &plain);
        D3D11_VIEWPORT port = { 0, 0, (float)(1 + i), 1, 0, 1 };
        context->Draw(4, 0);
        context->Begin(seen);
        context->RSSetViewports(1, &port);
        context->Draw(4, 0);
        context->End(seen);
        context->Draw(4, 0);
        if (i & 1) context->ClearRenderTargetView(p.target, red);
        context->Draw(4, 0);
        while (context->GetData(seen, &n, sizeof n, 0) != S_OK) Sleep(0);
        check(n == 1u + i, "a query counts the draws between its marks", (long long)n, i);
        colours(p.texture, SIDE, got);
        check(got[0] == colour_of(77) && got[SIDE * SIDE - 1] == (i & 1 ? 0xFF0000FF : colour_of(77)), "a clear is between the draws around it", got[0], got[SIDE * SIDE - 1]);
    }
    context->ClearState();
    drop(seen); drop(square); drop(moving); drop(plain); drop(p);
}

// Two threads that take turns with one context, as a program may that locks for itself.
struct Turns { HANDLE turn[2]; Picture p; Buffer *square, *b[2], *spare; int bad; };
static void take_turns(Turns *t, int me) {
    static uint32_t got[2][SIDE * SIDE];
    for (int i = 0; i < 150; i++) {
        WaitForSingleObject(t->turn[me], INFINITE);
        // The other's last draws are there, whoever asks.
        if (i || me) {
            colours(t->p.texture, SIDE, got[me]);
            uint32_t want = colour_of(me ? 200 : 100);
            if (got[me][0] != want || got[me][SIDE * SIDE - 1] != want) t->bad++;
            if (buffer_of(context, stages[1], 1) != t->b[!me]) t->bad++;
        }
        // An object that the other bound and that this one lets go of.
        drop(t->spare);
        for (int k = 0; k < 3; k++) context->PSSetConstantBuffers(1, 1, &t->b[me]);
        t->spare = buffer(16, D3D11_BIND_CONSTANT_BUFFER);
        context->GSSetConstantBuffers(1, 1, &t->spare);
        context->Draw(4, 0);
        SetEvent(t->turn[!me]);
    }
}
static DWORD WINAPI other_thread(void *at) { take_turns((Turns *)at, 1); return 0; }
static void threads() {
    Turns t = {};
    float c[2][4];
    colour_to(200, c[0]); colour_to(100, c[1]);
    for (int i = 0; i < 2; i++) { t.turn[i] = CreateEventA(nullptr, FALSE, !i, nullptr); t.b[i] = buffer(16, D3D11_BIND_CONSTANT_BUFFER, c[i]); }
    t.p = picture(SIDE);
    t.square = buffer(sizeof corners, D3D11_BIND_VERTEX_BUFFER, corners);
    ready(context, t.square, t.p.target, SIDE);
    HANDLE h = CreateThread(nullptr, 0, other_thread, &t, 0, nullptr);
    take_turns(&t, 0);
    WaitForSingleObject(h, INFINITE);
    check(!t.bad, "two threads that take turns", t.bad);
    context->ClearState();
    drop(t.spare); drop(t.square); drop(t.p);
    for (int i = 0; i < 2; i++) { CloseHandle(t.turn[i]); drop(t.b[i]); }
    CloseHandle(h);
}
// And two at once, which ID3D11Multithread allows.
struct AtOnce { ID3D11Multithread *lock; Buffer *b[2]; volatile LONG bad; volatile LONG stop; };
static DWORD WINAPI at_once(void *at) {
    AtOnce *a = (AtOnce *)at;
    Buffer *none = nullptr;
    for (int i = 0; !a->stop; i++) {
        // Without the lock, for a place that the other sets only with it.
        context->VSSetConstantBuffers(9, 1, &a->b[i & 1]);
        if (i % 16 == 0) { a->lock->Enter(); context->VSSetConstantBuffers(8, 1, &none); if (i % 64 == 0) context->ClearState(); a->lock->Leave(); }
        // Objects come and go meanwhile.
        if (i % 8 == 0) buffer(16, D3D11_BIND_CONSTANT_BUFFER)->Release();
    }
    return 0;
}
static void multithread() {
    AtOnce a = {};
    if (FAILED(context->QueryInterface(__uuidof(ID3D11Multithread), (void **)&a.lock))) { puts("  (no ID3D11Multithread)"); return; }
    BOOL was = a.lock->SetMultithreadProtected(TRUE);
    check(a.lock->GetMultithreadProtected(), "the context can be protected");
    for (Buffer *&b : a.b) b = buffer(16, D3D11_BIND_CONSTANT_BUFFER);
    HANDLE h = CreateThread(nullptr, 0, at_once, &a, 0, nullptr);
    for (int i = 0; i < 20000; i++) {
        a.lock->Enter();
        for (int k = 0; k < 3; k++) context->VSSetConstantBuffers(8, 1, &a.b[i & 1]);
        if (buffer_of(context, stages[0], 8) != a.b[i & 1]) InterlockedIncrement(&a.bad);
        a.lock->Leave();
        for (int k = 0; k < 3; k++) context->PSSetConstantBuffers(8, 1, &a.b[i & 1]);
    }
    a.stop = 1;
    WaitForSingleObject(h, INFINITE);
    CloseHandle(h);
    check(!a.bad, "two threads at once, with the context's lock", a.bad);
    for (int k = 0; k < 4; k++) context->VSSetConstantBuffers(8, 1, &a.b[0]);
    check(buffer_of(context, stages[0], 8) == a.b[0], "and one alone afterwards");
    a.lock->SetMultithreadProtected(was);
    context->ClearState();
    drop(a.lock); drop(a.b[0]); drop(a.b[1]);
}
static void two_devices() {
    ID3D11Device *other = nullptr;
    Context *theirs = nullptr;
    must(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &other, nullptr, &theirs), "D3D11CreateDevice");
    Buffer *a[2] = { buffer(16, D3D11_BIND_CONSTANT_BUFFER), buffer(16, D3D11_BIND_CONSTANT_BUFFER) };
    Buffer *b[2] = { buffer(16, D3D11_BIND_CONSTANT_BUFFER, nullptr, D3D11_USAGE_DEFAULT, 0, 0, 0, other), buffer(16, D3D11_BIND_CONSTANT_BUFFER, nullptr, D3D11_USAGE_DEFAULT, 0, 0, 0, other) };
    for (int i = 0; i < 200; i++) {
        for (int k = 0; k < 1 + i % 4; k++) context->VSSetConstantBuffers(0, 1, &a[i >> 1 & 1]);
        for (int k = 0; k < 1 + i % 3; k++) theirs->VSSetConstantBuffers(0, 1, &b[i >> 2 & 1]);
        if (i % 5 == 0) { context->ClearState(); check(!buffer_of(context, stages[0], 0), "one is cleared"); context->VSSetConstantBuffers(0, 1, &a[i >> 1 & 1]); }
        check(buffer_of(context, stages[0], 0) == a[i >> 1 & 1] && buffer_of(theirs, stages[0], 0) == b[i >> 2 & 1], "two contexts have their own", i);
    }
    // One goes, and another may come where it was.
    for (int i = 0; i < 6; i++) {
        theirs->VSSetConstantBuffers(0, 1, &b[0]);
        theirs->ClearState();
        drop(b[0]); drop(b[1]); drop(theirs); drop(other);
        must(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &other, nullptr, &theirs), "D3D11CreateDevice");
        check(!buffer_of(theirs, stages[0], 0), "a new context has nothing");
        for (Buffer *&x : b) x = buffer(16, D3D11_BIND_CONSTANT_BUFFER, nullptr, D3D11_USAGE_DEFAULT, 0, 0, 0, other);
        for (int k = 0; k < 1 + i % 3; k++) theirs->VSSetConstantBuffers(0, 1, &b[i & 1]);
        check(buffer_of(theirs, stages[0], 0) == b[i & 1], "and gets what is set");
        check(buffer_of(context, stages[0], 0), "the first context has its own still");
    }
    context->ClearState();
    drop(a[0]); drop(a[1]); drop(b[0]); drop(b[1]); drop(theirs); drop(other);
}

int main(int count, char **given) {
    must(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context), "D3D11CreateDevice");
    make_things();
    static const struct { const char *name; void (*run)(); } parts[] = {
        { "identity", identity }, { "repeated", [] { repeated(context); } }, { "hazards", hazards }, { "cleared", cleared }, { "hooks", hooks }, { "lifetimes", lifetimes },
        { "private data", private_data }, { "order", order }, { "threads", threads }, { "two devices", two_devices }, { "multithread", multithread }, { "repeated again", [] { repeated(context); } },
    };
    for (const auto &p : parts) { if (count > 1 && strcmp(given[1], p.name)) continue; part = p.name; p.run(); }
    printf("calls: %d wrong of %d\n", wrong, checks);
    fflush(stdout);
    return wrong != 0;
}
