// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// A bridge with something that looks like a Direct3D 11 context to Mast and counts the calls that arrive: for host/calls.c. It draws nothing.
#include <string.h>

#include "../../include/mbi.h"

typedef struct Thing { const void *const *v; int count; } Thing;
typedef struct Context { const void *const *v; uint32_t type; } Context;
#include "context.h"

static int arrived;
static Thing *refused;              // no context takes this one
static void (*between)(void);       // the program's, called in the middle of the next call that sets something
static Thing things[8];
static struct {
    Thing *buffers[6][14], *samplers[6][16], *views[6][128], *shaders[6], *layout, *raster, *depth, *index, *blend, *vertex[32];
    uint32_t topology, ref, format, offset, mask, ports, rects, strides[32], offsets[32];
    float factor[4], port[96];
    int32_t rect[64];
} now[2];
#define NOW now[c->type]

static void meanwhile(void) { void (*f)(void) = between; between = 0; if (f) f(); }
static void put(Thing **to, Thing *a) { arrived++; *to = a == refused ? 0 : a; }
static void puts_all(Thing **to, uint32_t start, uint32_t count, Thing *const *list) { arrived++; meanwhile(); for (uint32_t i = 0; i < count; i++) to[start + i] = list[i] == refused ? 0 : list[i]; }
static void gives(Thing *const *from, uint32_t start, uint32_t count, Thing **list) { for (uint32_t i = 0; i < count; i++) { list[i] = from[start + i]; if (list[i]) list[i]->count++; } }
static void give(Thing *a, Thing **to) { gives(&a, 0, 1, to); }

static int32_t QueryInterface(Context *c, const void *iid, void **out) { (void)iid; *out = c; return 0; }
static uint32_t AddRef(Context *c) { (void)c; return 2; }
static uint32_t Release(Context *c) { (void)c; return 1; }
#define STAGE(S, i) \
    static void S##SetConstantBuffers(Context *c, uint32_t start, uint32_t count, Thing *const *list) { puts_all(NOW.buffers[i], start, count, list); } \
    static void S##SetSamplers(Context *c, uint32_t start, uint32_t count, Thing *const *list) { puts_all(NOW.samplers[i], start, count, list); } \
    static void S##SetShaderResources(Context *c, uint32_t start, uint32_t count, Thing *const *list) { puts_all(NOW.views[i], start, count, list); } \
    static void S##SetShader(Context *c, Thing *a, void *instances, uint32_t count) { (void)instances, (void)count; put(&NOW.shaders[i], a); } \
    static void S##GetConstantBuffers(Context *c, uint32_t start, uint32_t count, Thing **list) { gives(NOW.buffers[i], start, count, list); } \
    static void S##GetSamplers(Context *c, uint32_t start, uint32_t count, Thing **list) { gives(NOW.samplers[i], start, count, list); } \
    static void S##GetShaderResources(Context *c, uint32_t start, uint32_t count, Thing **list) { gives(NOW.views[i], start, count, list); } \
    static void S##GetShader(Context *c, Thing **a, void *instances, uint32_t *count) { (void)instances, (void)count; give(NOW.shaders[i], a); }
STAGE(VS, 0) STAGE(PS, 1) STAGE(GS, 2) STAGE(HS, 3) STAGE(DS, 4) STAGE(CS, 5)
static void IASetInputLayout(Context *c, Thing *a) { put(&NOW.layout, a); }
static void IAGetInputLayout(Context *c, Thing **a) { give(NOW.layout, a); }
static void RSSetState(Context *c, Thing *a) { put(&NOW.raster, a); }
static void RSGetState(Context *c, Thing **a) { give(NOW.raster, a); }
static void IASetPrimitiveTopology(Context *c, uint32_t t) { arrived++; NOW.topology = t; }
static void IAGetPrimitiveTopology(Context *c, uint32_t *t) { *t = NOW.topology; }
static void OMSetDepthStencilState(Context *c, Thing *a, uint32_t ref) { put(&NOW.depth, a); NOW.ref = ref; }
static void OMGetDepthStencilState(Context *c, Thing **a, uint32_t *ref) { give(NOW.depth, a); *ref = NOW.ref; }
static void IASetIndexBuffer(Context *c, Thing *a, uint32_t format, uint32_t offset) { put(&NOW.index, a); NOW.format = format; NOW.offset = offset; }
static void IAGetIndexBuffer(Context *c, Thing **a, uint32_t *format, uint32_t *offset) { give(NOW.index, a); *format = NOW.format; *offset = NOW.offset; }
static void OMSetBlendState(Context *c, Thing *a, const float *factor, uint32_t mask) {
    static const float ones[4] = { 1, 1, 1, 1 };
    put(&NOW.blend, a);
    memcpy(NOW.factor, factor ? factor : ones, 16);
    NOW.mask = mask;
}
static void OMGetBlendState(Context *c, Thing **a, float *factor, uint32_t *mask) { give(NOW.blend, a); memcpy(factor, NOW.factor, 16); *mask = NOW.mask; }
static void RSSetViewports(Context *c, uint32_t count, const float *list) { arrived++; NOW.ports = count; memcpy(NOW.port, list, 24 * count); }
static void RSGetViewports(Context *c, uint32_t *count, float *list) { *count = NOW.ports; memcpy(list, NOW.port, 24 * NOW.ports); }
static void RSSetScissorRects(Context *c, uint32_t count, const int32_t *list) { arrived++; NOW.rects = count; memcpy(NOW.rect, list, 16 * count); }
static void RSGetScissorRects(Context *c, uint32_t *count, int32_t *list) { *count = NOW.rects; memcpy(list, NOW.rect, 16 * NOW.rects); }
static void IASetVertexBuffers(Context *c, uint32_t start, uint32_t count, Thing *const *list, const uint32_t *strides, const uint32_t *offsets) {
    puts_all(NOW.vertex, start, count, list);
    memcpy(NOW.strides + start, strides, 4 * count);
    memcpy(NOW.offsets + start, offsets, 4 * count);
}
static void IAGetVertexBuffers(Context *c, uint32_t start, uint32_t count, Thing **list, uint32_t *strides, uint32_t *offsets) {
    gives(NOW.vertex, start, count, list);
    memcpy(strides, NOW.strides + start, 4 * count);
    memcpy(offsets, NOW.offsets + start, 4 * count);
}
static uint32_t GetType(Context *c) { return c->type; }
// The draws, with what they were given and the topology that was set, in one number that their order changes too.
static uint32_t drawn;
static void drew(Context *c, uint32_t kind, uint32_t a, uint32_t b, uint32_t d, uint32_t e, uint32_t f) {
    uint32_t all[] = { kind, a, b, d, e, f, NOW.topology };
    for (int i = 0; i < 7; i++) drawn = drawn * 31 + all[i];
    arrived++;
}
static void Draw(Context *c, uint32_t count, uint32_t start) { drew(c, 0, count, start, 0, 0, 0); }
static void DrawIndexed(Context *c, uint32_t count, uint32_t start, int32_t base) { drew(c, 1, count, start, base, 0, 0); }
static void DrawInstanced(Context *c, uint32_t count, uint32_t instances, uint32_t start, uint32_t first) { drew(c, 2, count, instances, start, first, 0); }
static void DrawIndexedInstanced(Context *c, uint32_t count, uint32_t instances, uint32_t start, int32_t base, uint32_t first) { drew(c, 3, count, instances, start, base, first); }
static void Dispatch(Context *c, uint32_t x, uint32_t y, uint32_t z) { drew(c, 4, x, y, z, 0, 0); }
static void GetDevice(Context *c, Thing **device);
static uint32_t Drawn(void) { uint32_t n = drawn; drawn = 0; return n; }
static const int *Counter(void) { return &arrived; }
static void OMSetRenderTargets(Context *c, uint32_t count, void *list, void *depth) { (void)count, (void)list, (void)depth; arrived++; memset(NOW.views, 0, sizeof NOW.views); }
static void ClearState(Context *c) { arrived++; memset(&NOW, 0, sizeof NOW); }
static void VSSetConstantBuffers1(Context *c, uint32_t start, uint32_t count, Thing *const *list, const uint32_t *first, const uint32_t *constants) { (void)first, (void)constants; puts_all(NOW.buffers[0], start, count, list); }
static void SomethingNew(Context *c) { arrived++; memset(&NOW, 0, sizeof NOW); }

static int32_t thing_query(Thing *a, const void *iid, void **out) { (void)iid; a->count++; *out = a; return 0; }
static uint32_t thing_more(Thing *a) { return ++a->count; }
static uint32_t thing_less(Thing *a) { return --a->count; }
static const void *const thing_table[] = { thing_query, thing_more, thing_less };
static const mbi_function thing_methods[] = { { "QueryInterface", "ipqQ", 0 }, { "AddRef", "Ip", 0 }, { "Release", "Ip", 0 } };
static const mbi_interface interfaces[5];
#define thing interfaces[0]
#define context interfaces[1]
#define lock interfaces[2]
static const void *const to_thing[] = { &thing };

#define M(result, name, types, arguments) { #name, types, to_thing },
static const mbi_function methods[] = { METHODS };
#undef M
#define M(result, name, types, arguments) (const void *)name,
static const void *table[] = { METHODS };
#undef M
static const void *const to_context[] = { &context };
// The object by which a program says that several threads have the context.
static int32_t set_protected(void *self, int32_t on) { (void)self; return on; }
static const void *const lock_table[] = { thing_query, thing_more, thing_less, set_protected };
static Thing lock_object = { lock_table, 1 };
static const mbi_function lock_methods[] = { { "QueryInterface", "ipqQ", 0 }, { "AddRef", "Ip", 0 }, { "Release", "Ip", 0 }, { "SetMultithreadProtected", "ipi", 0 } };
static const void *const to_lock[] = { &lock };
// Something of the sound's.
static const mbi_function sound_methods[] = { { "QueryInterface", "ipqQ", 0 }, { "AddRef", "Ip", 0 }, { "Release", "Ip", 0 }, { "SetVolume", "ipi", 0 } };
static const void *const to_sound[] = { &interfaces[4] };
static int32_t set_volume(void *self, int32_t to) { (void)self; return to + 1; }
static const void *const sound_table[] = { thing_query, thing_more, thing_less, set_volume };
static Thing sound_object = { sound_table, 1 };
static Thing *TheSound(void) { return &sound_object; }

// Its device, which only says that several threads may use it.
static uint32_t GetCreationFlags(void *self) { (void)self; return 0; }
static const void *const device_table[] = { thing_query, thing_more, thing_less, GetCreationFlags };
static Thing device_object = { device_table, 1 };
static void GetDevice(Context *c, Thing **device) { (void)c; device_object.count++; *device = &device_object; }
static const mbi_function device_methods[] = { { "QueryInterface", "ipqQ", 0 }, { "AddRef", "Ip", 0 }, { "Release", "Ip", 0 }, { "GetCreationFlags", "Ip", 0 } };

static Context contexts[2] = { { table, 0 }, { table, 1 } };
static Context *TheContext(uint32_t type) { return &contexts[type]; }
static Thing *TheThing(uint32_t i) { things[i].v = thing_table; things[i].count++; return &things[i]; }
static Thing *TheLock(void) { return &lock_object; }
static const char *const names[] = {
#define M(result, name, types, arguments) #name,
    METHODS
#undef M
};
static int32_t Arrived(void) { int n = arrived; arrived = 0; (void)names; return n; }
static void Refuse(Thing *a) { refused = a; }
static void Between(void (*f)(void)) { between = f; }
static int32_t Nothing(void) { return 0; }

static const void *const callback[] = { "v" };
static const mbi_export exports[] = {
    { "TheContext", (void *)TheContext, "OI", to_context, 0 }, { "TheThing", (void *)TheThing, "OI", to_thing, 0 }, { "TheLock", (void *)TheLock, "O", to_lock, 0 },
    { "Refuse", (void *)Refuse, "vO", to_thing, 0 }, { "Between", (void *)Between, "vc", callback, 0 }, { "Nothing", (void *)Nothing, "i", 0, 0 }, { "Arrived", (void *)Arrived, "i", 0, 0 },
    { "Drawn", (void *)Drawn, "I", 0, 0 }, { "Counter", (void *)Counter, "L", 0, 0 }, { "TheSound", (void *)TheSound, "O", to_sound, 0 },
};
static const mbi_module modules[] = { { "mbicontext.dll", exports, sizeof exports / sizeof *exports, 0 } };
static const mbi_interface interfaces[5] = {
    { { 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x72 }, "ID3D11Buffer", thing_methods, 3 },
    { { 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x72 }, "ID3D11DeviceContext", methods, sizeof methods / sizeof *methods },
    { { 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x72 }, "ID3D11Multithread", lock_methods, 4 },
    { { 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x72 }, "ID3D11Device", device_methods, 4 },
    { { 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x72 }, "IAudioTest", sound_methods, 4 },
};
static mbi_status attach(const mbi_host *host) { (void)host; return MBI_OK; }
static const mbi_bridge bridge = { MBI_ABI_VERSION, sizeof(mbi_bridge), "context", "1", "AGPL-3.0-only", modules, 1, interfaces, 5, attach, 0 };
__attribute__((visibility("default"))) const mbi_bridge *mbi_bridge_entry(void) { return &bridge; }
