// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The DLL that program.c uses, see both.h.
#define LIBRARY
#include "both.h"

int number = 41;
static __declspec(thread) int attached = 7;
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void *more) { (void)h; (void)more; if (why == DLL_PROCESS_ATTACH) number++; if (why == DLL_THREAD_ATTACH) attached += 1; return TRUE; }

int kind(void) {
#ifdef __arm64ec__
    return attached >= 7 ? 1 : -1;
#else
    return attached >= 7 ? 0 : -1;
#endif
}
long long integers(int a, long long b, short c, signed char d, unsigned e, long long f, int g, int h, int i, long long j) {
    return a + 2 * b + 3 * c + 4 * d + 5LL * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j;
}
double reals(double a, float b, double c, float d, double e, float f, double g) { return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g; }
double mixed(int a, double b, long long c, float d, double e, int f, float g) { return a + 2 * b + 3 * (double)c + 4 * d + 5 * e + 6 * f + 7 * g; }
S8 eight(S8 a, int b) { a.a += b; a.b -= b; return a; }
F8 floats(F8 a, float b) { a.a += b; a.b -= b; return a; }
S16 sixteen(S16 a, long long b) { a.a += b; a.b -= b; return a; }
D24 three(D24 a, double b) { a.a += b; a.b -= b; a.c *= b; return a; }
All structures(S1 a, Parts b, S8 c, F8 d, S16 e, D24 f, S40 g, int h) {
    All r = { a, b, c, d, e, f, g };
    r.one.a += h; r.parts.c += h; r.eight.b += h; r.floats.b += h; r.sixteen.b += h; r.reals.c += h; r.forty.a[9] += h;
    return r;
}
double list(const char *kinds, va_list v) {
    double sum = 0;
    for (; *kinds; kinds++) switch (*kinds) {
        case 'i': sum += va_arg(v, int); break;
        case 'l': sum += (double)va_arg(v, long long); break;
        case 'd': sum += va_arg(v, double); break;
        case 's': { S16 s = va_arg(v, S16); sum += (double)(s.a + s.b); break; }
        case 'e': { S8 s = va_arg(v, S8); sum += s.a + s.b; break; }
    }
    return sum;
}
double many(const char *kinds, ...) { va_list v; va_start(v, kinds); double r = list(kinds, v); va_end(v); return r; }
int nest(Few back, int depth) { return depth <= 0 ? 1 : back(depth - 1) + 1; }
void sort(int *a, int n, Compare compare) {
    if (n < 2) return;
    int p = a[n / 2], i = 0, j = n - 1;
    while (i <= j) {
        while (compare(&a[i], &p) < 0) i++;
        while (compare(&a[j], &p) > 0) j--;
        if (i <= j) { int t = a[i]; a[i++] = a[j]; a[j--] = t; }
    }
    sort(a, j + 1, compare);
    sort(a + i, n - i, compare);
}
int call_all(Integers i, Reals r, Mixed m, Structures s, Many v) {
    S1 a = { 1 }; Parts b = { 2, 3, 4 }; S8 c = { 5, 6 }; F8 d = { 7, 8 }; S16 e = { 9, 10 }; D24 f = { 11, 12, 13 };
    S40 g = { { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 } };
    int good = i(1, 2, 3, -4, 5, 6, 7, 8, 9, 10) == integers(1, 2, 3, -4, 5, 6, 7, 8, 9, 10);
    good |= (r(1, 2, 3, 4, 5, 6, 7) == reals(1, 2, 3, 4, 5, 6, 7)) << 1;
    good |= (m(1, 2, 3, 4, 5, 6, 7) == mixed(1, 2, 3, 4, 5, 6, 7)) << 2;
    All one = s(a, b, c, d, e, f, g, 20), two = structures(a, b, c, d, e, f, g, 20);
    good |= (one.one.a == 21 && one.parts.c == 24 && one.eight.a == 5 && one.floats.a == 7 && one.sixteen.b == two.sixteen.b && one.reals.c == 33 && one.forty.a[9] == 29) << 3;
    good |= (v("idlse", 1, 2.5, 3LL, e, c) == 1 + 2.5 + 3 + 19 + 11) << 4;
    return good;
}
__declspec(noinline) int read_at(volatile int *at) { return *at; }
int guarded(Few f, int a, int *order) {
    int r = 0;
    __try { r = f(a); } __except (*order = *order * 10 + 1, GetExceptionCode() == STATUS_INTEGER_OVERFLOW ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER) { r = (int)GetExceptionCode(); }
    return r;
}
int finally_around(Few f, int a, int *order) {
    int r = 0;
    __try { r = f(a); } __finally { *order = *order * 10 + (AbnormalTermination() ? 2 : 3); }
    return r;
}
void raise_it(unsigned code, ULONG_PTR what) { RaiseException(code, 0, 1, &what); }
void through(void (*f)(void *), void *a) { f(a); number++; }
int next(int a) { return a + 1; }
