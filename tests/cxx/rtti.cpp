// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/cxx/rtti.cpp: run-time type information and the runtime's C++ classes, in Microsoft's ABI. dynamic_cast
// down, across, to void and through virtual bases; typeid and type_info; bad_cast and bad_typeid, which the
// runtime throws; std::exception, which it exports; and operators new and delete. It has no headers: the classes
// are declared as Visual C++'s are, so the names the compiler gives them are the runtime's.

extern "C" __declspec(dllimport) int puts(const char *);
extern "C" __declspec(dllimport) void exit(int);
extern "C" __declspec(dllimport) void *__stdcall GetProcessHeap();
extern "C" __declspec(dllimport) void *__stdcall HeapAlloc(void *, unsigned, decltype(sizeof 0));
extern "C" __declspec(dllimport) int __stdcall HeapFree(void *, unsigned, void *);
extern "C" int _fltused = 0;
// The type descriptors that the compiler writes point to this; the program has its own.
void *type_info_table[2] __asm__("??_7type_info@@6B@");

class __declspec(dllimport) type_info {
public:
    virtual ~type_info();
    const char *name() const;
    const char *raw_name() const;
    bool operator==(const type_info &) const;
    bool operator!=(const type_info &) const;
private:
    mutable void *data;
    char decorated[1];
};
namespace std {
using ::type_info;
class __declspec(dllimport) exception {
public:
    exception();
    exception(const char *const &);
    exception(const exception &);
    exception &operator=(const exception &);
    virtual ~exception();
    virtual const char *what() const;
private:
    const char *text;
    int owns;
};
class __declspec(dllimport) bad_cast : public exception {
public:
    bad_cast(const char *message = "bad cast");
    bad_cast(const bad_cast &);
    virtual ~bad_cast();
};
class __declspec(dllimport) bad_typeid : public exception {
public:
    bad_typeid(const char *message = "bad typeid");
    bad_typeid(const bad_typeid &);
    virtual ~bad_typeid();
};
}

#ifdef LOCAL_NEW
// vcruntime140.dll has no operators new and delete: a program links its own.
void *operator new(decltype(sizeof 0) n) { return HeapAlloc(GetProcessHeap(), 0, n); }
void *operator new[](decltype(sizeof 0) n) { return HeapAlloc(GetProcessHeap(), 0, n); }
void operator delete(void *p) noexcept { HeapFree(GetProcessHeap(), 0, p); }
void operator delete[](void *p) noexcept { HeapFree(GetProcessHeap(), 0, p); }
void operator delete(void *p, decltype(sizeof 0)) noexcept { HeapFree(GetProcessHeap(), 0, p); }
void operator delete[](void *p, decltype(sizeof 0)) noexcept { HeapFree(GetProcessHeap(), 0, p); }
#endif

static int failures, checks;
static void check(bool ok, const char *what) {
    checks++;
    if (!ok) { failures++; puts(what); }
}
static bool same_text(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

struct A { virtual ~A() {} int a = 1; };
struct B : A { int b = 2; };
struct C { virtual ~C() {} int c = 3; };
struct D : B, C { int d = 4; };
struct V { virtual ~V() {} int v = 5; };
struct E : virtual V { int e = 6; };
struct F : virtual V { int f = 7; };
struct G : E, F { int g = 8; };
struct H : private A { A *self() { return this; } };
struct I : A {};
struct J : A {};
struct K : I, J {};
struct Error : std::exception {
    Error() : std::exception("own") {}
    const char *what() const override { return "error"; }
};

// Types whose names are more than a class's, by names of the usual library's shape.
namespace std {
template <typename T> struct char_traits;
template <typename T> class allocator;
template <typename T, typename U = char_traits<T>, typename V = allocator<T>> class basic_string {};
template <typename T, typename U = allocator<T>> class vector {};
template <typename T, typename U> struct pair {};
template <typename K, typename V, typename W = allocator<pair<const K, V>>> class map {};
}
enum Color { red };
enum class Small : char { one };
union Either { int i; float f; };
struct Outer { struct Inner {}; };
namespace { struct Hidden {}; }
namespace game {
template <int N> struct Fixed {};
template <typename... T> struct Pack {};
template <unsigned long long N, bool B> struct Two {};
class Thing {};
}
#ifdef _WIN64
#define WIDE " __ptr64"
#else
#define WIDE ""
#endif
static void name_is(const type_info &type, const char *wanted) {
    if (same_text(type.name(), wanted)) { checks++; return; }
    check(false, "FAIL a type's name, which should be, and is:");
    puts(wanted);
    puts(type.name());
}
static void names() {
    name_is(typeid(int), "int");
    name_is(typeid(bool), "bool");
    name_is(typeid(unsigned long long), "unsigned __int64");
    name_is(typeid(int *), "int *" WIDE);
    name_is(typeid(const A *), "struct A const *" WIDE);
    name_is(typeid(int **), "int *" WIDE " *" WIDE);
    name_is(typeid(const int *const *), "int const *" WIDE " const *" WIDE);
    name_is(typeid(volatile int *), "int volatile *" WIDE);
    name_is(typeid(Color), "enum Color");
    name_is(typeid(Either), "union Either");
    name_is(typeid(Outer::Inner), "struct Outer::Inner");
    name_is(typeid(Hidden), "struct `anonymous namespace'::Hidden");
    name_is(typeid(int[4]), "int [4]");
    name_is(typeid(int[2][3]), "int [2][3]");
    name_is(typeid(int (*)[4]), "int (*" WIDE ")[4]");
    name_is(typeid(void(int)), "void __cdecl(int)");
    name_is(typeid(void (*)()), "void (__cdecl*)(void)");
    name_is(typeid(A (*)(A &, const A &, A &, ...)), "struct A (__cdecl*)(struct A &" WIDE ",struct A const &" WIDE ",struct A &" WIDE ",...)");
    name_is(typeid(int (*(*)(int))(char)), "int (__cdecl*(__cdecl*)(int))(char)");
    name_is(typeid(std::basic_string<char>), "class std::basic_string<char,struct std::char_traits<char>,class std::allocator<char> >");
    name_is(typeid(std::vector<int>), "class std::vector<int,class std::allocator<int> >");
    name_is(typeid(std::pair<game::Thing, game::Thing>), "struct std::pair<class game::Thing,class game::Thing>");
    name_is(typeid(std::map<int, std::vector<game::Thing *>>), "class std::map<int,class std::vector<class game::Thing *" WIDE ",class std::allocator<class game::Thing *" WIDE "> >,"
        "class std::allocator<struct std::pair<int const ,class std::vector<class game::Thing *" WIDE ",class std::allocator<class game::Thing *" WIDE "> > > > >");
    name_is(typeid(std::pair<int &, A &&>), "struct std::pair<int &" WIDE ",struct A &&" WIDE ">");
    name_is(typeid(std::vector<void (*)(A *, A *)>), "class std::vector<void (__cdecl*)(struct A *" WIDE ",struct A *" WIDE "),class std::allocator<void (__cdecl*)(struct A *" WIDE ",struct A *" WIDE ")> >");
    name_is(typeid(game::Fixed<-5>), "struct game::Fixed<-5>");
    name_is(typeid(game::Fixed<0>), "struct game::Fixed<0>");
    name_is(typeid(game::Fixed<300>), "struct game::Fixed<300>");
    name_is(typeid(game::Pack<>), "struct game::Pack<>");
    name_is(typeid(game::Pack<int, char, A>), "struct game::Pack<int,char,struct A>");
    name_is(typeid(game::Two<1ull << 40, true>), "struct game::Two<1099511627776,1>");
    name_is(typeid(game::Two<~0ull, false>), "struct game::Two<-1,0>");
    name_is(typeid(int A::*), "int A::*" WIDE);
    name_is(typeid(const int A::*), "int const A::*" WIDE);
    name_is(typeid(A A::*const *), "struct A A::*" WIDE " const *" WIDE);
#ifdef _WIN64
    name_is(typeid(void (A::*)(int)), "void (__cdecl A::*)(int) __ptr64");
    name_is(typeid(int (A::*)(A *, A *) volatile), "int (__cdecl A::*)(struct A * __ptr64,struct A * __ptr64)volatile __ptr64");
    name_is(typeid(int (A::**)(int)), "int (__cdecl A::** __ptr64)(int) __ptr64");
#endif
    name_is(typeid(int (&(*)())[3]), "int (&" WIDE " (__cdecl*)(void))[3]");
    name_is(typeid(void (*const *)(int)), "void (__cdecl*const *" WIDE ")(int)");
    name_is(typeid(std::vector<const int[3]>), "class std::vector<int const [3],class std::allocator<int const [3]> >");
    name_is(typeid(decltype(nullptr)), "std::nullptr_t");
    // What isn't known stays as the compiler wrote it.
    struct Local {};
    check(typeid(Local).name()[0] == '?', "FAIL a type within a function");
}

// Kept from the optimiser, so that each cast is done at run time.
template <typename T> T *opaque(T *p) { T *volatile q = p; return q; }

extern "C" void entry() {
    D d;
    A *a = opaque<A>(&d);
    check(dynamic_cast<D *>(a) == &d, "FAIL down to D");
    check(dynamic_cast<C *>(a) == static_cast<C *>(&d), "FAIL across to C");
    C *c = opaque<C>(&d);
    check(dynamic_cast<B *>(c) == static_cast<B *>(&d), "FAIL across from C to B");
    check(dynamic_cast<D *>(c) == &d, "FAIL down from the second base");
    check(dynamic_cast<void *>(c) == static_cast<void *>(&d), "FAIL to void");
    A plain;
    check(dynamic_cast<D *>(opaque<A>(&plain)) == nullptr, "FAIL a wrong cast gives null");
    check(dynamic_cast<C *>(opaque<A>(&plain)) == nullptr, "FAIL a wrong cast across gives null");

    G g;
    V *v = opaque<V>(&g);
    check(dynamic_cast<G *>(v) == &g, "FAIL down from a virtual base");
    check(dynamic_cast<E *>(v) == static_cast<E *>(&g), "FAIL to E from a virtual base");
    check(dynamic_cast<F *>(v) == static_cast<F *>(&g), "FAIL to F from a virtual base");
    check(dynamic_cast<void *>(v) == static_cast<void *>(&g), "FAIL to void from a virtual base");
    E *e = opaque<E>(&g);
    check(dynamic_cast<F *>(e) == static_cast<F *>(&g), "FAIL across between virtual bases");

    H h;
    check(dynamic_cast<H *>(opaque<A>(h.self())) == nullptr, "FAIL down through a private base");
    K k;
    A *ka = opaque<A>(static_cast<I *>(&k));
    check(dynamic_cast<K *>(ka) == &k, "FAIL down with A twice");
    check(dynamic_cast<J *>(ka) == static_cast<J *>(&k), "FAIL across with A twice");

    check(typeid(*a) == typeid(D), "FAIL typeid of an object");
    check(typeid(*a) != typeid(A), "FAIL typeid differs");
    check(same_text(typeid(*a).name(), "struct D"), typeid(*a).name());
    check(same_text(typeid(*a).raw_name(), ".?AUD@@"), "FAIL raw_name");
    names();
    check(typeid(*v) == typeid(G), "FAIL typeid through a virtual base");

    int caught = 0;
    try { D &r = dynamic_cast<D &>(*opaque<A>(&plain)); (void)r; }
    catch (std::bad_cast &x) { caught = 1; check(x.what() != nullptr, "FAIL bad_cast's text"); }
    check(caught == 1, "FAIL bad_cast");
    caught = 0;
    try { D &r = dynamic_cast<D &>(*opaque<A>(&plain)); (void)r; }
    catch (std::exception &x) { caught = 2; check(same_text(x.what(), "Bad dynamic_cast!"), x.what()); }
    check(caught == 2, "FAIL bad_cast as std::exception");
    caught = 0;
    try { std::bad_cast b = std::bad_cast(); throw b; }
    catch (std::bad_cast x) { caught = 3; check(same_text(x.what(), "bad cast"), "FAIL bad_cast's own text"); }
    check(caught == 3, "FAIL a thrown bad_cast by value");
    caught = 0;
    try { A *none = opaque<A>(nullptr); (void)typeid(*none); }
    catch (std::bad_typeid &) { caught = 4; }
    check(caught == 4, "FAIL bad_typeid");

    caught = 0;
    try { throw std::exception("hello"); }
    catch (std::exception &x) { caught = 5; check(same_text(x.what(), "hello"), "FAIL std::exception's text"); }
    check(caught == 5, "FAIL std::exception");
    caught = 0;
    try { throw Error(); }
    catch (std::exception &x) { caught = 6; check(same_text(x.what(), "error"), "FAIL a class of the program's"); }
    check(caught == 6, "FAIL a program's exception class");
    std::exception empty;
    check(same_text(empty.what(), "Unknown exception"), "FAIL an exception without text");
    std::exception first("one"), second(first);
    second = std::exception("two");
    check(same_text(first.what(), "one") && same_text(second.what(), "two"), "FAIL copies of std::exception");

    int *many = new int[1000];
    for (int i = 0; i < 1000; i++) many[i] = i;
    check(many[999] == 999, "FAIL new[]");
    delete[] many;
    A *one = new D;
    check(dynamic_cast<D *>(one) != nullptr, "FAIL new");
    delete one;

    if (failures == 0) puts("rtti: all passed");
    exit(failures ? 1 : 0);
}
