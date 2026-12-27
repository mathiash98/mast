// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What program.c and library.c of this folder call of each other. Each is built as x86-64 and as ARM64EC code.
#pragma once
#include <stdarg.h>
#include <windows.h>

typedef struct { char a; } S1;
// None of 3, 5, 6 or 7 bytes: Clang 23 passes those by value where x86-64 code has their address.
typedef struct { short a, b; int c; } Parts;
typedef struct { int a, b; } S8;
typedef struct { float a, b; } F8;
typedef struct { long long a, b; } S16;
typedef struct { double a, b, c; } D24;
typedef struct { int a[10]; } S40;

typedef long long (*Integers)(int, long long, short, signed char, unsigned, long long, int, int, int, long long);
typedef double (*Reals)(double, float, double, float, double, float, double);
typedef double (*Mixed)(int, double, long long, float, double, int, float);
typedef int (*Few)(int);
typedef int (*Compare)(const void *, const void *);
typedef struct { S1 one; Parts parts; S8 eight; F8 floats; S16 sixteen; D24 reals; S40 forty; } All;
typedef All (*Structures)(S1, Parts, S8, F8, S16, D24, S40, int);
typedef double (*Many)(const char *, ...);

#ifdef LIBRARY
#define SHARED __declspec(dllexport)
#else
#define SHARED __declspec(dllimport)
#endif
SHARED long long integers(int a, long long b, short c, signed char d, unsigned e, long long f, int g, int h, int i, long long j);
SHARED double reals(double a, float b, double c, float d, double e, float f, double g);
SHARED double mixed(int a, double b, long long c, float d, double e, int f, float g);
SHARED S8 eight(S8 a, int b);
SHARED F8 floats(F8 a, float b);
SHARED S16 sixteen(S16 a, long long b);
SHARED D24 three(D24 a, double b);
SHARED All structures(S1 a, Parts b, S8 c, F8 d, S16 e, D24 f, S40 g, int h);
SHARED double many(const char *kinds, ...);
SHARED double list(const char *kinds, va_list v);
SHARED int nest(Few back, int depth);
SHARED void sort(int *a, int n, Compare compare);
SHARED int call_all(Integers i, Reals r, Mixed m, Structures s, Many v);
SHARED int read_at(volatile int *at);
SHARED int guarded(Few f, int a, int *order);
SHARED int finally_around(Few f, int a, int *order);
SHARED void raise_it(unsigned code, ULONG_PTR what);
SHARED void through(void (*f)(void *), void *a);
SHARED int next(int a);
SHARED int kind(void);
SHARED extern int number;
