// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// More of the C library's functions that Mast has as code of the program's own, signatures/guest.s and guest32.s, against plain
// loops: searching, joining, letters without their case, kinds of letters, and whole numbers near one. Also how long each takes, alone
// and in eight threads at once.
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static int checks, failures;
static void check(int good, const char *what, int a, int b, int c) { checks++; if (!good && failures++ < 20) printf("letters.c: %s with %d, %d, %d\n", what, a, b, c); }
static uint32_t seed = 11;
static unsigned any(void) { seed = seed * 1103515245 + 12345; return seed >> 16 & 0x7FFF; }
static uint64_t bits(void) { return (uint64_t)any() << 60 ^ (uint64_t)any() << 45 ^ (uint64_t)any() << 30 ^ (uint64_t)any() << 15 ^ any(); }

typedef int (__cdecl *Kind)(int);
typedef unsigned short (__cdecl *Wide)(unsigned short);
typedef int (__cdecl *KindOf)(unsigned short, unsigned short);
typedef double (__cdecl *Real)(double);
typedef float (__cdecl *Small)(float);
static HMODULE m, u;
static void *of(const char *name) { void *p = (void *)GetProcAddress(m, name); return p ? p : (void *)GetProcAddress(u, name); }

static int letter(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
// Units of one or two bytes.
static int at(const void *p, int unit, size_t i) { return unit == 1 ? ((const uint8_t *)p)[i] : ((const uint16_t *)p)[i]; }
static void put(void *p, int unit, size_t i, int c) { if (unit == 1) ((uint8_t *)p)[i] = (uint8_t)c; else ((uint16_t *)p)[i] = (uint16_t)c; }

static uint8_t *a, *b, *ea, *eb;
static void text(int unit) {
    void *(__cdecl *last)(const void *, int) = of(unit == 1 ? "strrchr" : "wcsrchr"), *(__cdecl *find)(const void *, const void *) = of(unit == 1 ? "strstr" : "wcsstr");
    void *(__cdecl *copy)(void *, const void *) = of(unit == 1 ? "strcpy" : "wcscpy"), *(__cdecl *append)(void *, const void *) = of(unit == 1 ? "strcat" : "wcscat");
    void *(__cdecl *some)(void *, const void *, size_t) = of(unit == 1 ? "strncpy" : "wcsncpy");
    void *(__cdecl *low)(void *) = of(unit == 1 ? "_strlwr" : "_wcslwr"), *(__cdecl *up)(void *) = of(unit == 1 ? "_strupr" : "_wcsupr");
    int (__cdecl *compare)(const void *, const void *) = of(unit == 1 ? "_stricmp" : "_wcsicmp"), (__cdecl *part)(const void *, const void *, size_t) = of(unit == 1 ? "_strnicmp" : "_wcsnicmp");
    for (int n = 0; n < 150; n++) for (int o = 0; o < 17; o++) {
        // To the last unit before the end of the page, and at each place in 16 bytes.
        uint8_t *p = ea - (n + 1 + o) * unit, *q = eb - (2 * n + 2 + o * 5 % 17) * unit;
        // Few letters, so that they come again.
        for (int i = 0; i < n; i++) put(p, unit, i, "aAbB@["[any() % 6]);
        put(p, unit, n, 0);
        for (int k = 0; k < 7; k++) {
            int c = "aAbB@[\0"[k], w = -1;
            for (int i = 0; i <= n; i++) if (at(p, unit, i) == c) w = i;
            check(last(p, c) == (w < 0 ? NULL : p + w * unit), "the last one", n, o, c);
        }
        if (unit == 1) for (int k = 0; k < 4; k++) {
            void *(__cdecl *memory)(const void *, int, size_t) = of("memchr");
            int c = "aB[\0"[k], w = -1, size = k == 3 ? n : (int)(any() % (n + 1));
            for (int i = size; i-- > 0;) if (p[i] == c) w = i;
            check(memory(p, c + 0x300, size) == (w < 0 ? NULL : p + w), "memchr", n, o, c);
            if (w >= 0) check(memory(p, c, (size_t)-1) == p + w, "memchr without an end", n, o, c);
        }
        for (int k = 0; k < 4; k++) {
            int from = n ? any() % n : 0, size = k ? (int)(any() % 5) : n - from; if (from + size > n) size = n - from;
            memcpy(q, p + from * unit, size * unit); put(q, unit, size, 0);
            if (k == 3 && size) put(q, unit, size - 1, 'x');
            int w = -1; for (int i = 0; i + size <= n && w < 0; i++) if (!memcmp(p + i * unit, q, size * unit)) w = i;
            check(find(p, q) == (w < 0 ? NULL : p + w * unit), "a text in another", n, o, k);
        }
        put(q - unit, unit, 0, 0x5A);
        memset(q, 0x33, (n + 1) * unit);
        check(copy(q, p) == q && !memcmp(p, q, (n + 1) * unit) && at(q - unit, unit, 0) == 0x5A, "the copy", n, o, 0);
        int m = any() % (n + 1);
        put(q, unit, m, 0);
        check(append(q, p) == q && !memcmp(p, q, m * unit) && !memcmp(q + m * unit, p, (n + 1) * unit) && at(q - unit, unit, 0) == 0x5A, "the text behind another", n, o, m);
        for (int k = 0; k < 3; k++) {
            int count = k == 0 ? m : k == 1 ? n : n + 1 + any() % 40, good = 1;
            uint8_t *t = eb - (count + o) * unit;
            put(t - unit, unit, 0, 0x5A); memset(t, 0x33, count * unit);
            good = some(t, p, count) == t && at(t - unit, unit, 0) == 0x5A;
            for (int i = 0; i < count; i++) good &= at(t, unit, i) == (i < n ? at(p, unit, i) : 0);
            check(good, "a part of a text", n, o, count);
        }
        // Without case: the same, and with one letter that isn't.
        copy(q, p);
        for (int i = 0; i < n; i++) { int c = at(q, unit, i); if (any() & 1 && c != '@' && c != '[') put(q, unit, i, c ^ 32); }
        check(compare(p, q) == 0 && part(p, q, n + 7) == 0 && part(p, q, (size_t)-1) == 0, "the same letters", n, o, 0);
        if (n) {
            int i = any() % n, x = letter(at(p, unit, i)), y;
            do y = 1 + any() % 127; while (letter(y) == x);
            put(q, unit, i, y); y = letter(y);
            int s = x < y ? -1 : 1;
            check(compare(p, q) == s && compare(q, p) == -s && part(p, q, n) == s && part(p, q, i + 1) == s && part(p, q, i) == 0, "letters without case", n, o, i);
            // Letters beyond ASCII, after others that are the same: the runtime's, with all it was called with.
            put(q, unit, i, 0xC0); put(p, unit, i, 0xC0);
            check(compare(p, q) == 0 && part(p, q, n) == 0, "the same other letter", n, o, i);
            put(p, unit, i, 0xFE);
            check(compare(p, q) == 1 && part(p, q, n) == 1 && part(p, q, i + 1) == 1 && part(p, q, i) == 0 && part(q, p, n) == -1, "other letters", n, o, i);
        }
        int good = low(q) == q;
        for (int i = 0; at(q, unit, i); i++) good &= at(q, unit, i) < 'A' || at(q, unit, i) > 'Z';
        good &= up(q) == q;
        for (int i = 0; at(q, unit, i); i++) good &= at(q, unit, i) < 'a' || at(q, unit, i) > 'z';
        check(good, "the case of a text", n, o, 0);
    }
}

// What a function gives, by whole numbers only.
static double near_one(double x, int way) {
    if (!(x > -4503599627370496.0 && x < 4503599627370496.0)) return x;
    long long t = (long long)x; volatile double behind = x - (double)t, r = (double)t;
    if (way == 0 && behind < 0) r -= 1;
    if (way == 1 && behind > 0) r += 1;
    if (way == 3 && behind >= 0.5) r += 1;
    if (way == 3 && behind <= -0.5) r -= 1;
    uint64_t v, w; double d = r; memcpy(&v, &d, 8); memcpy(&w, &x, 8); v = v << 1 >> 1 | w >> 63 << 63; memcpy(&d, &v, 8);
    return d;
}
static int same(double x, double y) { return !memcmp(&x, &y, 8); }
static void numbers(void) {
    static const char *names[] = { "floor", "ceil", "trunc", "round" }, *small[] = { "floorf", "ceilf", "truncf", "roundf" };
    static const double some[] = { 0, 0.25, 0.49999999999999994, 0.5, 0.75, 0.9999999999999999, 1, 1.5, 2, 2.5, 8388607.5, 8388608, 16777217, 2147483646.5, 2147483647, 2147483647.5, 2147483648, 2147483648.5, 4294967295.5,
        1125899906842623.75, 2251799813685247.5, 4503599627370495.5, 4503599627370496, 9007199254740993, 1e300, 5e-324, 2.3e-308, 1.0 / 0.0 };
    double (__cdecl *part)(double, double *) = of("modf"); float (__cdecl *small_part)(float, float *) = of("modff");
    Real size = of("fabs"), root = of("sqrt");
    for (int i = 0; i < 40000; i++) {
        double x; uint64_t v;
        if (i < 56) x = i & 1 ? -some[i / 2] : some[i / 2];
        else { v = bits(); if (i & 1) v = (v & 0x800FFFFFFFFFFFFF) | (uint64_t)(1023 - 3 + any() % 60) << 52; memcpy(&x, &v, 8); if (x != x) continue; }
        for (int k = 0; k < 4; k++) { Real f = of(names[k]); if (f) check(same(f(x), near_one(x, k)), names[k], i, k, (int)(x > -2e9 && x < 2e9 ? x : 0)); }
        float y = (float)x; volatile float yy = y;
        for (int k = 0; k < 4; k++) { Small f = of(small[k]); if (f) { volatile float r = f(y); check(same(r, near_one(yy, k)), small[k], i, k, 0); } }
        double whole = 9, whole_wanted = near_one(x, 2), rest = part(x, &whole); volatile double wanted = x == whole_wanted ? 0 : x - whole_wanted; if (wanted == 0 && x == whole_wanted) { uint64_t w; memcpy(&w, &x, 8); wanted = w >> 63 ? -0.0 : 0.0; }
        check(same(whole, whole_wanted) && same(rest, wanted), "modf", i, 0, 0);
        if (small_part) { float w = 9; volatile float r = small_part(y, &w); check(same(w, near_one(yy, 2)) && (double)r + (double)w == yy, "modff", i, 0, 0); }
        double s = size(x); check(s >= 0 && (s == x || s == -x) && !same(s, -0.0), "fabs", i, 0, 0);
        if (x > 1e-290 && x < 1e290) { double r = root(x), e = (r * r - x) / x; check(e < 1e-15 && e > -1e-15, "sqrt", i, 0, 0); }
    }
    volatile double none = 0; none = none / none; double w = 0;
    check(size(none) != size(none) && part(none, &w) != part(none, &w) && w != w && same(root(0), 0) && same(root(-0.0), -0.0), "what isn't a number", 0, 0, 0);
    for (int k = 0; k < 4; k++) { Real f = of(names[k]); if (f) check(f(none) != f(none), names[k], -1, 0, 0); }
}

static void kinds(void) {
    static const struct { const char *name, *wide; int mask; } of_kind[] = { { "isalpha", "iswalpha", 0x103 }, { "isupper", "iswupper", 1 }, { "islower", "iswlower", 2 }, { "isdigit", "iswdigit", 4 }, { "isxdigit", "iswxdigit", 0x80 },
        { "isspace", "iswspace", 8 }, { "ispunct", "iswpunct", 0x10 }, { "isalnum", "iswalnum", 0x107 }, { "isgraph", "iswgraph", 0x117 }, { "isprint", "iswprint", 0x157 }, { "iscntrl", "iswcntrl", 0x20 } };
    KindOf table = of("iswctype"); Kind lower = of("tolower"), upper = of("toupper"); Wide wide_lower = of("towlower"), wide_upper = of("towupper");
    for (int c = 0; c < 256; c++) {
        for (int k = 0; k < 11; k++) {
            Kind f = of(of_kind[k].name); int (__cdecl *w)(unsigned short) = of(of_kind[k].wide);
            int wanted = table((unsigned short)c, (unsigned short)of_kind[k].mask); if (c == 9 && of_kind[k].mask == 0x157) wanted = 0;
            if (c < 128) check(f(c) == wanted, of_kind[k].name, c, f(c), wanted);
            check(w((unsigned short)c) == wanted, of_kind[k].wide, c, w((unsigned short)c), wanted);
        }
        if (c < 128) {
            int up = c >= 'a' && c <= 'z' ? c - 32 : c;
            check(lower(c) == letter(c) && upper(c) == up && wide_lower((unsigned short)c) == letter(c) && wide_upper((unsigned short)c) == up, "the case of a letter", c, 0, 0);
        }
    }
    check(lower(-1) == -1 && upper(-1) == -1 && ((Kind)of("isalpha"))(-1) == 0, "EOF", 0, 0, 0);
}

static Kind one; static volatile LONG begun, ended; static volatile LONG64 done;
static DWORD WINAPI caller(void *x) {
    LONG64 n = 0; int sum = 0; (void)x;
    while (!begun) SwitchToThread();
    for (; !ended; n += 64) for (int i = 0; i < 64; i++) sum += one('A' + i % 32);
    InterlockedAdd64(&done, n);
    return sum;
}
static double at_once(int threads) {
    HANDLE h[8]; LARGE_INTEGER f, x, y; QueryPerformanceFrequency(&f); begun = ended = 0; done = 0;
    for (int i = 0; i < threads; i++) h[i] = CreateThread(NULL, 0, caller, NULL, 0, NULL);
    Sleep(30); QueryPerformanceCounter(&x); begun = 1; Sleep(100); ended = 1;
    for (int i = 0; i < threads; i++) { WaitForSingleObject(h[i], INFINITE); CloseHandle(h[i]); }
    QueryPerformanceCounter(&y);
    return (double)(y.QuadPart - x.QuadPart) * 1e9 * threads / (double)f.QuadPart / (double)done;
}

int main(void) {
    m = LoadLibraryW(L"msvcrt.dll"); u = LoadLibraryW(L"ucrtbase.dll");
    a = VirtualAlloc(NULL, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); b = VirtualAlloc(NULL, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD old;
    VirtualProtect(a + 0x3000, 0x1000, PAGE_NOACCESS, &old); VirtualProtect(b + 0x3000, 0x1000, PAGE_NOACCESS, &old);
    ea = a + 0x3000; eb = b + 0x3000;
    text(1); text(2); kinds(); numbers();
    static char name[64] = "a name of 27 letters, or so", other[64] = "A Name of 27 Letters, or So", place[128];
    static wchar_t wide[64] = L"a name of 27 letters, or so", wide_other[64] = L"A Name of 27 Letters, or So";
    volatile size_t sink = 0; volatile double real = 0; LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f);
    // The best of five.
#define BEST(what, n, x) { double best = 1e30; for (int k = 0; k < 5; k++) { QueryPerformanceCounter(&t0); for (int i = 0; i < n; i++) x; QueryPerformanceCounter(&t1); double t = (double)(t1.QuadPart - t0.QuadPart) * 1e9 / (double)f.QuadPart / n; if (t < best) best = t; } printf("%s %.1f  ", what, best); }
    void *(__cdecl *copy)(void *, const void *) = of("strcpy"), *(__cdecl *append)(void *, const void *) = of("strcat"), *(__cdecl *find)(const void *, const void *) = of("strstr"), *(__cdecl *last)(const void *, int) = of("strrchr");
    void *(__cdecl *some)(void *, const void *, size_t) = of("strncpy"), *(__cdecl *memory)(const void *, int, size_t) = of("memchr");
    int (__cdecl *compare)(const void *, const void *) = of("_stricmp"), (__cdecl *part)(const void *, const void *, size_t) = of("_strnicmp"), (__cdecl *wide_compare)(const void *, const void *) = of("_wcsicmp");
    Kind alpha = of("isalpha"), lower = of("tolower"); Real down = of("floor"), root = of("sqrt"); double (__cdecl *split)(double, double *) = of("modf"); double whole;
    printf("nanoseconds: ");
    BEST("isalpha", 200000, sink += alpha('a' + (i & 31))) BEST("tolower", 200000, sink += lower('A' + (i & 31))) BEST("_stricmp", 100000, sink += compare(name, other)) BEST("_strnicmp", 100000, sink += part(name, other, 27))
    BEST("_wcsicmp", 100000, sink += wide_compare(wide, wide_other)) BEST("strstr", 100000, sink += (size_t)find(name, "so")) BEST("strrchr", 100000, sink += (size_t)last(name, 'n')) BEST("strcpy and strcat", 100000, (copy(place, name), append(place, other)))
    BEST("strncpy", 100000, some(place, name, 40)) BEST("memchr", 100000, sink += (size_t)memory(name, 's', 27)) BEST("floor", 200000, real += down(i * 0.7)) BEST("modf", 200000, real += split(i * 0.7, &whole)) BEST("sqrt", 200000, real += root(i * 0.7))
    one = lower;
    double alone = at_once(1), eight = at_once(8);
    printf("tolower in eight threads %.1f, in one %.1f", eight, alone);
    check(eight < 10 * alone + 100, "eight that ask at once", (int)alone, (int)eight, 0);
    (void)sink; (void)real;
    printf("\nletters: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
