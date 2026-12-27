// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Objects with several bases, made by a DLL (-DDLL) of one kind of code and used and derived from by a program of the other: calls through
// the second base go by a function that moves `this` and jumps on, which has no frame of its own.
#include <stdio.h>
struct Name { virtual int name(int a) = 0; virtual ~Name() {} };
struct Size { virtual double size(double a, int b) = 0; virtual ~Size() {} long long more[3]; };
struct Big { long long a[5]; };
struct Give { virtual Big give(int a, double b, float c, long long d, int e, double f) = 0; virtual ~Give() {} };
struct All : virtual Name, Size, Give {};
extern "C" __declspec(dllexport) All *make(int own);
extern "C" __declspec(dllexport) double use(Name *n, Size *s, Give *g);

struct Object : All {
    int own;
    Object(int o) : own(o) {}
    int name(int a) override { return own + a; }
    double size(double a, int b) override { return own * a + b; }
    Big give(int a, double b, float c, long long d, int e, double f) override { return { { own + a, (long long)(b * 2), (long long)(c * 4), d, (long long)(e + f) } }; }
};
#ifdef DLL
All *make(int own) { return new Object(own); }
double use(Name *n, Size *s, Give *g) {
    Big b = g->give(1, 2.5, 3.25f, 1LL << 40, 5, 6);
    return n->name(1) + s->size(2, 3) + (double)(b.a[0] + b.a[1] + b.a[2] + b.a[4]) + (b.a[3] == 1LL << 40 ? 0.5 : 0);
}
#else
int main() {
    int failed = 0;
    All *theirs = make(100);
    Object *mine = new Object(1000);
    for (int i = 0; i < 1000; i++) {
        Name *n = theirs; Size *s = theirs; Give *g = theirs;
        Big b = g->give(i, 1.5, 0.5f, -7, 1, 2);
        if (n->name(i) != 100 + i || s->size(0.5, i) != 50 + i || b.a[0] != 100 + i || b.a[1] != 3 || b.a[2] != 2 || b.a[3] != -7 || b.a[4] != 3) failed++;
        if (use(mine, mine, mine) != 1001 + 2003 + 1001 + 5 + 13 + 11 + 0.5 || use(n, s, g) != 101 + 203 + 101 + 5 + 13 + 11 + 0.5) failed++;
    }
    delete theirs;
    printf("objects: %d wrong\n", failed);
    return failed != 0;
}
#endif
