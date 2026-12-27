// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// tests/speed/draws.c: what a game's Direct3D 11 calls cost the thread that makes them. Each row draws triangles into a picture of 8 by 8
// pixels, and is the median of its rounds, in nanoseconds for each draw:
//
//   draws        nothing but DrawIndexed
//   95 / 0       a vertex buffer and two constant buffers are set before each draw, and a constant buffer is mapped before each eighth. So
//                many of a hundred settings are what the context has already
//   95 / 0, no map

#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define DRAWS 32768
#define MOST 51
static ID3D11Device *device;
static ID3D11DeviceContext *context;
static ID3D11Query *done;
static void must(HRESULT r, const char *what) { if (FAILED(r)) { printf("%s failed: %lx\n", what, r); ExitProcess(1); } }
static ID3D11Buffer *buffer(UINT size, UINT bind, int dynamic, const void *data) {
    D3D11_BUFFER_DESC d = { size, dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT, bind, dynamic ? D3D11_CPU_ACCESS_WRITE : 0, 0, 0 };
    D3D11_SUBRESOURCE_DATA s = { data, 0, 0 };
    ID3D11Buffer *b = NULL;
    must(ID3D11Device_CreateBuffer(device, &d, data ? &s : NULL, &b), "CreateBuffer");
    return b;
}
static void finish(void) {
    BOOL is = FALSE;
    ID3D11DeviceContext_End(context, (ID3D11Asynchronous *)done);
    while (ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous *)done, &is, sizeof is, 0) != S_OK) Sleep(1);
}
static int order(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static uint32_t random_state = 1;
static uint32_t random_number(void) { random_state = random_state * 1664525 + 1013904223; return random_state >> 8; }

enum { POOL = 64 };
static ID3D11Buffer *vertices[POOL], *of_vs[POOL], *of_ps[POOL], *mapped, *indices;
// One round: nanoseconds for a draw.
static double drawn(int sets, int same, int maps) {
    static uint8_t which[DRAWS][3];
    for (int i = 0; sets && i < DRAWS; i++) for (int k = 0; k < 3; k++) {
        uint8_t last = i ? which[i - 1][k] : 0;
        which[i][k] = random_number() % 100 < (uint32_t)same ? last : (uint8_t)((last + 1 + random_number() % (POOL - 1)) % POOL);
    }
    const UINT stride = 8, offset = 0;
    LARGE_INTEGER from, to, f;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&from);
    for (int i = 0; i < DRAWS; i++) {
        if (sets) {
            ID3D11DeviceContext_IASetVertexBuffers(context, 0, 1, &vertices[which[i][0]], &stride, &offset);
            ID3D11DeviceContext_VSSetConstantBuffers(context, 0, 1, &of_vs[which[i][1]]);
            ID3D11DeviceContext_PSSetConstantBuffers(context, 0, 1, &of_ps[which[i][2]]);
        }
        if (maps && i % 8 == 0) {
            D3D11_MAPPED_SUBRESOURCE m;
            if (SUCCEEDED(ID3D11DeviceContext_Map(context, (ID3D11Resource *)mapped, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
                for (int k = 0; k < 16; k++) ((float *)m.pData)[k] = 0;
                ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)mapped, 0);
            }
        }
        ID3D11DeviceContext_DrawIndexed(context, 3, 0, 0);
    }
    QueryPerformanceCounter(&to);
    finish();
    return (double)(to.QuadPart - from.QuadPart) * 1e9 / (double)f.QuadPart / DRAWS;
}

static const char code[] =
    "cbuffer a : register(b0) { float4 move; } cbuffer b : register(b1) { float4 more; }"
    "float4 vs(float2 at : AT) : SV_Position { return float4(at, 0, 1) + move + more; }"
    "cbuffer c : register(b0) { float4 colour; }"
    "float4 ps() : SV_Target { return colour; }";
int main(int count, char **given) {
    int rounds = count > 1 ? atoi(given[1]) : 9;
    if (rounds < 1 || rounds > MOST) rounds = 9;
    must(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &device, NULL, &context), "D3D11CreateDevice");
    ID3DBlob *vs = NULL, *ps = NULL;
    must(D3DCompile(code, sizeof code - 1, NULL, NULL, NULL, "vs", "vs_4_0", 0, 0, &vs, NULL), "D3DCompile vs");
    must(D3DCompile(code, sizeof code - 1, NULL, NULL, NULL, "ps", "ps_4_0", 0, 0, &ps, NULL), "D3DCompile ps");
    ID3D11VertexShader *vertex; ID3D11PixelShader *pixel; ID3D11InputLayout *layout; ID3D11Texture2D *target; ID3D11RenderTargetView *view;
    must(ID3D11Device_CreateVertexShader(device, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), NULL, &vertex), "CreateVertexShader");
    must(ID3D11Device_CreatePixelShader(device, ID3D10Blob_GetBufferPointer(ps), ID3D10Blob_GetBufferSize(ps), NULL, &pixel), "CreatePixelShader");
    D3D11_INPUT_ELEMENT_DESC in = { "AT", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    must(ID3D11Device_CreateInputLayout(device, &in, 1, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), &layout), "CreateInputLayout");
    D3D11_TEXTURE2D_DESC d = { 8, 8, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0 };
    must(ID3D11Device_CreateTexture2D(device, &d, NULL, &target), "CreateTexture2D");
    must(ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)target, NULL, &view), "CreateRenderTargetView");
    D3D11_QUERY_DESC q = { D3D11_QUERY_EVENT, 0 };
    must(ID3D11Device_CreateQuery(device, &q, &done), "CreateQuery");
    static const float corners[] = { 0, 0, 0, 0.25f, 0.25f, 0 }, zeros[16];
    static const uint16_t order_of[] = { 0, 1, 2 };
    for (int i = 0; i < POOL; i++) {
        float colour[4] = { (float)i / POOL, 0, 0, 1 };
        vertices[i] = buffer(sizeof corners, D3D11_BIND_VERTEX_BUFFER, 0, corners);
        of_vs[i] = buffer(64, D3D11_BIND_CONSTANT_BUFFER, 0, zeros);
        of_ps[i] = buffer(16, D3D11_BIND_CONSTANT_BUFFER, 0, colour);
    }
    indices = buffer(6, D3D11_BIND_INDEX_BUFFER, 0, order_of);
    mapped = buffer(64, D3D11_BIND_CONSTANT_BUFFER, 1, zeros);
    D3D11_VIEWPORT port = { 0, 0, 8, 8, 0, 1 };
    const UINT stride = 8, offset = 0;
    ID3D11DeviceContext_OMSetRenderTargets(context, 1, &view, NULL);
    ID3D11DeviceContext_RSSetViewports(context, 1, &port);
    ID3D11DeviceContext_IASetPrimitiveTopology(context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_IASetInputLayout(context, layout);
    ID3D11DeviceContext_IASetVertexBuffers(context, 0, 1, &vertices[0], &stride, &offset);
    ID3D11DeviceContext_IASetIndexBuffer(context, indices, DXGI_FORMAT_R16_UINT, 0);
    ID3D11DeviceContext_VSSetShader(context, vertex, NULL, 0);
    ID3D11DeviceContext_PSSetShader(context, pixel, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(context, 0, 1, &of_vs[0]);
    ID3D11DeviceContext_VSSetConstantBuffers(context, 1, 1, &mapped);
    ID3D11DeviceContext_PSSetConstantBuffers(context, 0, 1, &of_ps[0]);
    static const struct { const char *name; int sets, same, maps; } rows[] = {
        { "draws", 0, 0, 0 }, { "95", 1, 95, 1 }, { "0", 1, 0, 1 }, { "95, no map", 1, 95, 0 }, { "0, no map", 1, 0, 0 },
    };
    // The rows take turns, so that what else the Mac does falls on all of them.
    enum { ROWS = sizeof rows / sizeof *rows };
    static double taken[ROWS][MOST];
    for (int i = 0; i < 2; i++) for (int r = 0; r < ROWS; r++) drawn(rows[r].sets, rows[r].same, rows[r].maps);
    for (int i = 0; i < rounds; i++) for (int r = 0; r < ROWS; r++) taken[r][i] = drawn(rows[r].sets, rows[r].same, rows[r].maps);
    for (int r = 0; r < ROWS; r++) {
        qsort(taken[r], rounds, sizeof(double), order);
        printf("%s%s %.1f", r ? "; " : "", rows[r].name, taken[r][rounds / 2]);
    }
    printf("\n");
    return 0;
}
