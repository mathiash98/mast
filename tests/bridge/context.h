// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The methods of the context in context.c, for both sides, in the order of its vtable: M(result, name, types for the bridge, arguments).
// They have the names of Direct3D 11's, by which Mast knows them, and only those that the test needs.
#define STAGES(X) X(VS) X(PS) X(GS) X(HS) X(DS) X(CS)
#define OF_STAGE(S) \
    M(void, S##SetConstantBuffers, "vpII{in:ID3D11Buffer*2}", (Context *c, uint32_t start, uint32_t count, Thing *const *list)) \
    M(void, S##SetSamplers, "vpII{in:ID3D11Buffer*2}", (Context *c, uint32_t start, uint32_t count, Thing *const *list)) \
    M(void, S##SetShaderResources, "vpII{in:ID3D11Buffer*2}", (Context *c, uint32_t start, uint32_t count, Thing *const *list)) \
    M(void, S##SetShader, "vpOpI", (Context *c, Thing *shader, void *instances, uint32_t count)) \
    M(void, S##GetConstantBuffers, "vpII{out:ID3D11Buffer*2}", (Context *c, uint32_t start, uint32_t count, Thing **list)) \
    M(void, S##GetSamplers, "vpII{out:ID3D11Buffer*2}", (Context *c, uint32_t start, uint32_t count, Thing **list)) \
    M(void, S##GetShaderResources, "vpII{out:ID3D11Buffer*2}", (Context *c, uint32_t start, uint32_t count, Thing **list)) \
    M(void, S##GetShader, "vpopp", (Context *c, Thing **shader, void *instances, uint32_t *count))
#define METHODS \
    M(int32_t, QueryInterface, "ipqQ", (Context *c, const void *iid, void **out)) \
    M(uint32_t, AddRef, "Ip", (Context *c)) \
    M(uint32_t, Release, "Ip", (Context *c)) \
    STAGES(OF_STAGE) \
    M(void, IASetInputLayout, "vpO", (Context *c, Thing *a)) \
    M(void, IAGetInputLayout, "vpo", (Context *c, Thing **a)) \
    M(void, RSSetState, "vpO", (Context *c, Thing *a)) \
    M(void, RSGetState, "vpo", (Context *c, Thing **a)) \
    M(void, IASetPrimitiveTopology, "vpI", (Context *c, uint32_t t)) \
    M(void, IAGetPrimitiveTopology, "vpp", (Context *c, uint32_t *t)) \
    M(void, OMSetDepthStencilState, "vpOI", (Context *c, Thing *a, uint32_t ref)) \
    M(void, OMGetDepthStencilState, "vpop", (Context *c, Thing **a, uint32_t *ref)) \
    M(void, IASetIndexBuffer, "vpOII", (Context *c, Thing *a, uint32_t format, uint32_t offset)) \
    M(void, IAGetIndexBuffer, "vpopp", (Context *c, Thing **a, uint32_t *format, uint32_t *offset)) \
    M(void, OMSetBlendState, "vpOpI", (Context *c, Thing *a, const float *factor, uint32_t mask)) \
    M(void, OMGetBlendState, "vpopp", (Context *c, Thing **a, float *factor, uint32_t *mask)) \
    M(void, RSSetViewports, "vpIp", (Context *c, uint32_t count, const float *list)) \
    M(void, RSGetViewports, "vppp", (Context *c, uint32_t *count, float *list)) \
    M(void, RSSetScissorRects, "vpIp", (Context *c, uint32_t count, const int32_t *list)) \
    M(void, RSGetScissorRects, "vppp", (Context *c, uint32_t *count, int32_t *list)) \
    M(void, IASetVertexBuffers, "vpII{in:ID3D11Buffer*2}pp", (Context *c, uint32_t start, uint32_t count, Thing *const *list, const uint32_t *strides, const uint32_t *offsets)) \
    M(void, IAGetVertexBuffers, "vpII{out:ID3D11Buffer*2}pp", (Context *c, uint32_t start, uint32_t count, Thing **list, uint32_t *strides, uint32_t *offsets)) \
    M(uint32_t, GetType, "Ip", (Context *c)) \
    M(void, Draw, "vpII", (Context *c, uint32_t count, uint32_t start)) \
    M(void, OMSetRenderTargets, "vpIpp", (Context *c, uint32_t count, void *list, void *depth)) \
    M(void, ClearState, "vp", (Context *c)) \
    M(void, VSSetConstantBuffers1, "vpII{in:ID3D11Buffer*2}pp", (Context *c, uint32_t start, uint32_t count, Thing *const *list, const uint32_t *first, const uint32_t *constants)) \
    M(void, SomethingNew, "vp", (Context *c)) \
    M(void, DrawIndexed, "vpIIi", (Context *c, uint32_t count, uint32_t start, int32_t base)) \
    M(void, DrawInstanced, "vpIIII", (Context *c, uint32_t count, uint32_t instances, uint32_t start, uint32_t first)) \
    M(void, DrawIndexedInstanced, "vpIIIiI", (Context *c, uint32_t count, uint32_t instances, uint32_t start, int32_t base, uint32_t first)) \
    M(void, Dispatch, "vpIII", (Context *c, uint32_t x, uint32_t y, uint32_t z)) \
    M(void, GetDevice, "vpo", (Context *c, Thing **device))
