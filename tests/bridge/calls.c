// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Which calls of a Direct3D 11 context reach the engine, see host/calls.c: with context.c, which counts them. A call that changes nothing
// may stay away after the first few, and with the word "all" as argument none does. All others have to arrive, and in the end each getter
// says what was set last.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct Thing Thing;
typedef struct Context Context;
#include "context.h"
struct Thing { struct { int32_t (WINAPI *QueryInterface)(Thing *, const void *, void **); uint32_t (WINAPI *AddRef)(Thing *), (WINAPI *Release)(Thing *); int32_t (WINAPI *SetMultithreadProtected)(Thing *, int32_t); } *v; };
struct Context { struct {
#define M(result, name, types, arguments) result (WINAPI *name) arguments;
    METHODS
#undef M
} *v; };
__declspec(dllimport) Context *WINAPI TheContext(uint32_t type);
__declspec(dllimport) Thing *WINAPI TheThing(uint32_t i), *WINAPI TheLock(void);
__declspec(dllimport) int32_t WINAPI Arrived(void), WINAPI Nothing(void);
__declspec(dllimport) void WINAPI Refuse(Thing *a), WINAPI Between(void (WINAPI *f)(void));

static Context *c;
static Thing *t[8];
static int wrong, all;
static void check(int right, const char *what, int a, int b) { if (!right) { wrong++; printf("wrong: %s (%d, %d)\n", what, a, b); fflush(stdout); } }
// How many of 100 equal calls arrive: all, or a few.
static void few(int n, const char *what) { check(all ? n == 100 : n >= 1 && n <= 2, what, n, 0); }
static void every(int n, int wanted, const char *what) { check(n == wanted, what, n, wanted); }

static const uint32_t strides[4] = { 4, 8, 12, 16 }, offsets[4] = { 0, 4, 8, 12 };
static const float factor[4] = { 1, 0.5f, 0, 1 }, ports[12] = { 0, 0, 8, 8, 0, 1, 1, 1, 4, 4, 0, 1 };
static const int32_t rects[8] = { 0, 0, 8, 8, 1, 1, 4, 4 };
// Every setter, by its number, with one of two values.
enum { SETTERS = 33 };
static void set(Context *c, int which, int value) {
    Thing *list[4] = { t[value], NULL, t[1 - value], t[value] };
    typedef void (WINAPI *Places)(Context *, uint32_t, uint32_t, Thing *const *);
    typedef void (WINAPI *Shader)(Context *, Thing *, void *, uint32_t);
#define PLACES(S) c->v->S##SetConstantBuffers, c->v->S##SetSamplers, c->v->S##SetShaderResources,
#define SHADER(S) c->v->S##SetShader,
    const Places places[18] = { STAGES(PLACES) };
    const Shader shaders[6] = { STAGES(SHADER) };
    if (which < 18) places[which](c, 3, 4, list);
    else if (which < 24) shaders[which - 18](c, t[value], NULL, 0);
    else switch (which) {
    case 24: c->v->IASetInputLayout(c, t[value]); break;
    case 25: c->v->RSSetState(c, t[value]); break;
    case 26: c->v->IASetPrimitiveTopology(c, 4 + value); break;
    case 27: c->v->OMSetDepthStencilState(c, t[value], 7 + value); break;
    case 28: c->v->IASetIndexBuffer(c, t[value], 42, 16 * value); break;
    case 29: c->v->OMSetBlendState(c, t[value], value ? factor : NULL, 0xFFFFFFFF); break;
    case 30: c->v->RSSetViewports(c, 1 + value, ports); break;
    case 31: c->v->RSSetScissorRects(c, 1 + value, rects); break;
    case 32: c->v->IASetVertexBuffers(c, 2, 4, list, strides, value ? offsets : strides); break;
    }
}
static int is(Context *c, int which, int value) {
    Thing *list[4] = { t[value], NULL, t[1 - value], t[value] }, *got[4] = { 0 };
    typedef void (WINAPI *Places)(Context *, uint32_t, uint32_t, Thing **);
    typedef void (WINAPI *Shader)(Context *, Thing **, void *, uint32_t *);
#define PLACES_OF(S) c->v->S##GetConstantBuffers, c->v->S##GetSamplers, c->v->S##GetShaderResources,
#define SHADER_OF(S) c->v->S##GetShader,
    const Places places[18] = { STAGES(PLACES_OF) };
    const Shader shaders[6] = { STAGES(SHADER_OF) };
    uint32_t a = 0, b = 0, st[4] = { 0 }, of[4] = { 0 };
    float f[96] = { 0 };
    int32_t r[64] = { 0 };
    int right = 1;
    if (which < 18) { places[which](c, 3, 4, got); right = !memcmp(got, list, sizeof list); }
    else if (which < 24) shaders[which - 18](c, got, NULL, NULL);
    else switch (which) {
    case 24: c->v->IAGetInputLayout(c, got); break;
    case 25: c->v->RSGetState(c, got); break;
    case 26: c->v->IAGetPrimitiveTopology(c, &a); return a == 4u + value;
    case 27: c->v->OMGetDepthStencilState(c, got, &a); right = a == 7u + value; break;
    case 28: c->v->IAGetIndexBuffer(c, got, &a, &b); right = a == 42 && b == 16u * value; break;
    case 29: c->v->OMGetBlendState(c, got, f, &a); right = a == 0xFFFFFFFF && f[1] == (value ? 0.5f : 1); break;
    case 30: c->v->RSGetViewports(c, &a, f); return a == 1u + value && !memcmp(f, ports, 24 * a);
    case 31: c->v->RSGetScissorRects(c, &a, r); return a == 1u + value && !memcmp(r, rects, 16 * a);
    case 32: c->v->IAGetVertexBuffers(c, 2, 4, got, st, of); right = !memcmp(got, list, sizeof list) && !memcmp(st, strides, 16) && !memcmp(of, value ? offsets : strides, 16); break;
    }
    for (int i = 0; i < 4; i++) if (got[i]) got[i]->v->Release(got[i]);
    return right && got[0] == t[value];
}

// A setter whose calls all change something isn't looked at for a while, and one that repeats is again after this.
static void wake(int which) { for (int i = 0; i < 2100; i++) set(c, which, 0); }

static void (WINAPI *before)(Context *, uint32_t, uint32_t, Thing *const *);
static int seen;
static void WINAPI hook(Context *c, uint32_t start, uint32_t count, Thing *const *list) { seen++; before(c, start, count, list); }
static void WINAPI in_the_middle(void) { set(c, 24, 1); set(c, 0, 1); }
static void WINAPI same_place(void) { for (int i = 0; i < 3; i++) set(c, 0, 0); }

int main(int count, char **given) {
    all = count > 1 && !strcmp(given[1], "all");
    c = TheContext(0);
    for (int i = 0; i < 8; i++) t[i] = TheThing(i);
    char what[80];
    for (int which = 0; which < SETTERS; which++) {
        wake(which);
        Arrived();
        for (int i = 0; i < 100; i++) set(c, which, 0);
        sprintf(what, "setter %d again and again", which);
        few(Arrived(), what);
        // Each that changes something arrives.
        for (int i = 0; i < 100; i++) set(c, which, i & 1);
        sprintf(what, "setter %d with two values in turn", which);
        every(Arrived(), 100, what);
        for (int value = 1; value >= 0; value--) { set(c, which, value); set(c, which, value); set(c, which, value); check(is(c, which, value), "a getter's answer", which, value); }
        // Calls that take it away, after which the same one has to arrive, and draws, which don't.
        static const struct { const char *name; int cuts; } calls[] = { { "Draw", 0 }, { "ClearState", 1 }, { "SomethingNew", 1 }, { "Nothing", 1 }, { "OMSetRenderTargets", 2 }, { "VSSetConstantBuffers1", 3 } };
        for (int k = 0; k < 6; k++) {
            wake(which);
            Arrived();
            for (int i = 0; i < 4; i++) set(c, which, 0);
            for (int i = 0; i < 100; i++) {
                Thing *other = t[2];
                switch (k) {
                case 0: c->v->Draw(c, 3, 0); break;
                case 1: c->v->ClearState(c); break;
                case 2: c->v->SomethingNew(c); break;
                case 3: Nothing(); break;
                case 4: c->v->OMSetRenderTargets(c, 0, NULL, NULL); break;
                case 5: c->v->VSSetConstantBuffers1(c, 3, 1, &other, strides, strides); break;
                }
                set(c, which, 0);
            }
            int n = Arrived() - (k == 3 ? 0 : 100), needed = calls[k].cuts == 1 || (calls[k].cuts == 2 && which < 18 && which % 3 == 2) || (calls[k].cuts == 3 && !which);
            sprintf(what, "setter %d after %s", which, calls[k].name);
            check(needed || all ? n >= 101 && n <= 104 : n <= 104, what, n, needed);
            if (!needed && !all && calls[k].cuts == 0) check(n <= 4, what, n, needed);
            check(is(c, which, 0), what, 1, 1);
        }
    }
    // One that the context doesn't take is asked for each time.
    Refuse(t[0]);
    for (int which = 0; which < SETTERS; which++) {
        if (which == 26 || which == 30 || which == 31) continue;
        Arrived();
        for (int i = 0; i < 100; i++) set(c, which, 0);
        sprintf(what, "setter %d with what is refused", which);
        every(Arrived(), 100, what);
    }
    Refuse(NULL);
    // A deferred context has every call, and its calls change nothing here.
    Context *deferred = TheContext(1);
    wake(0);
    Arrived();
    for (int i = 0; i < 4; i++) set(c, 0, 0);
    int first = 0;
    for (int i = 0; i < 100; i++) { set(deferred, 0, 1); set(c, 0, 0); }
    first = Arrived();
    check(all ? first == 204 : first >= 101 && first <= 104, "a deferred context beside the other", first, 0);
    check(is(c, 0, 0) && is(deferred, 0, 1), "each context has its own", 0, 0);
    // The program's code in the middle of a call.
    for (int i = 0; i < 20; i++) {
        for (int k = 0; k < 3; k++) { set(c, 24, 0); set(c, 0, 0); }
        if (i % 4 == 0) { wake(24); wake(0); wake(5); }
        Between(in_the_middle);
        set(c, 5, i & 1);
        check(is(c, 24, 1) && is(c, 0, 1), "what the program sets in the middle of a call", i, 0);
        set(c, 24, 0); set(c, 0, 0);
        check(is(c, 24, 0) && is(c, 0, 0), "and what it sets afterwards", i, 0);
        // The call that goes on has the last word.
        Between(same_place);
        set(c, 0, 1);
        check(is(c, 0, 1), "a call goes on after another to the same place", i, 0);
        for (int k = 0; k < 3; k++) set(c, 0, 0);
        check(is(c, 0, 0), "and the next one counts", i, 0);
    }
    // A method of the program's own in the vtable sees every call.
    DWORD was;
    for (int round = 0; round < 2; round++) {
        for (int i = 0; i < 4; i++) set(c, 0, 0);
        check(VirtualProtect(&c->v->VSSetConstantBuffers, sizeof(void *), PAGE_READWRITE, &was), "a vtable can be written to", 0, 0);
        before = c->v->VSSetConstantBuffers;
        c->v->VSSetConstantBuffers = hook;
        VirtualProtect(&c->v->VSSetConstantBuffers, sizeof(void *), was, &was);
        seen = 0;
        for (int i = 0; i < 100; i++) set(c, 0, 0);
        every(seen, 100, "calls that a hook sees");
        set(c, 0, 1);
        check(is(c, 0, 1), "what the hook passes on", 0, 0);
        VirtualProtect(&c->v->VSSetConstantBuffers, sizeof(void *), PAGE_READWRITE, &was);
        c->v->VSSetConstantBuffers = before;
        VirtualProtect(&c->v->VSSetConstantBuffers, sizeof(void *), was, &was);
    }
    // Several threads may have the context: every call arrives, until that is over.
    Thing *lock = TheLock();
    lock->v->SetMultithreadProtected(lock, 1);
    Arrived();
    for (int i = 0; i < 100; i++) set(c, 0, 0);
    every(Arrived(), 100, "calls while several threads may have the context");
    lock->v->SetMultithreadProtected(lock, 0);
    wake(0);
    Arrived();
    for (int i = 0; i < 100; i++) set(c, 0, 0);
    few(Arrived(), "calls when that is over");
    // Counts and places that no context has go to it as they are, and none of them is read here.
    c->v->PSSetShaderResources(c, 0, 0, NULL);
    c->v->PSSetShaderResources(c, 5, 0, NULL);
    printf("calls: %d wrong\n", wrong);
    fflush(stdout);
    return wrong != 0;
}
