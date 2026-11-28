// SPDX-License-Identifier: GPL-2.0-or-later
// cxx_contenedores.cpp - prueba de los contenedores de C++ del SaguiOS (D520, h520): <unordered_map>,
// <unordered_set> (y multi), <deque>, <queue>, <array>, <bitset> y <forward_list>.
//
// En el PC (con la libc y el runtime del PC; compila con las cabeceras de userland/libcxx/include):
//   g++ -std=gnu++17 -nostdinc++ -I userland/libcxx/include -o cxx_contenedores tests/cxx_contenedores.cpp
//       /usr/lib/x86_64-linux-gnu/libstdc++.so.6 -lm
// Dentro del SaguiOS: el mismo fuente, compilado por el Makefile a /apps/testes/cxx_contenedores.
// Cada contenedor se compara con un modelo sencillo (vector, map o un array). Escribe «todo bien»
// y sale con 0 si pasa todo.
#include <unordered_map>
#include <unordered_set>
#include <deque>
#include <queue>
#include <array>
#include <bitset>
#include <forward_list>
#include <list>
#include <vector>
#include <map>
#include <set>
#include <string>
#include <algorithm>
#include <functional>
#include <stdexcept>
#include <memory>
#include <cstdio>

static int fallos = 0, comprobaciones = 0;
#define VERIFICAR(c)                                                                  \
    do {                                                                              \
        comprobaciones++;                                                             \
        if (!(c)) { fallos++; printf("FALLO linea %d: %s\n", __LINE__, #c); }         \
    } while (0)

static unsigned semilla = 12345;
static unsigned azar() { semilla = semilla * 1103515245u + 12345u; return (semilla >> 8) & 0xFFFFFF; }

template <class I> static std::vector<int> hacia_vector(I a, I z)
{
    std::vector<int> v;
    for (; a != z; ++a) v.push_back(*a);
    return v;
}
template <class I> static bool ordenado(I a, I z)
{
    if (a == z) return true;
    I b = a;
    for (++b; b != z; ++a, ++b) if (*b < *a) return false;
    return true;
}

// Un tipo que cuenta sus instancias (fugas) y solo se puede mover o copiar bien.
static int vivos = 0;
struct Cuenta {
    int v;
    Cuenta(int x = 0) : v(x) { vivos++; }
    Cuenta(const Cuenta &o) : v(o.v) { vivos++; }
    Cuenta(Cuenta &&o) noexcept : v(o.v) { o.v = -1; vivos++; }
    Cuenta &operator=(const Cuenta &o) { v = o.v; return *this; }
    Cuenta &operator=(Cuenta &&o) noexcept { v = o.v; o.v = -1; return *this; }
    ~Cuenta() { vivos--; }
    bool operator==(const Cuenta &o) const { return v == o.v; }
    bool operator<(const Cuenta &o) const { return v < o.v; }
};
struct Lanza {
    static int cuantos;
    Lanza(int) { if (--cuantos < 0) throw 7; }
    Lanza(const Lanza &) { if (--cuantos < 0) throw 7; }
};
int Lanza::cuantos = 0;
struct HashMalo {   // todo al mismo cubo: cadenas largas
    size_t operator()(int) const { return 7; }
};

static void prueba_unordered_map()
{
    std::unordered_map<int, int> m;
    VERIFICAR(m.empty() && m.size() == 0 && m.begin() == m.end());
    VERIFICAR(m.find(3) == m.end() && m.count(3) == 0 && m.erase(3) == 0);
    std::map<int, int> modelo;
    for (int i = 0; i < 20000; i++) {
        int k = azar() % 3000, op = azar() % 4;
        if (op < 2) { m[k] = i; modelo[k] = i; }
        else if (op == 2) VERIFICAR(m.erase(k) == modelo.erase(k));
        else VERIFICAR(m.count(k) == modelo.count(k));
    }
    VERIFICAR(m.size() == modelo.size());
    size_t visto = 0;
    for (auto &p : m) { VERIFICAR(modelo.count(p.first) && modelo[p.first] == p.second); visto++; }
    VERIFICAR(visto == modelo.size());
    for (auto &p : modelo) { auto it = m.find(p.first); VERIFICAR(it != m.end() && it->second == p.second); }

    // Interfaz: insert, emplace, at, operator[] creando, try_emplace, insert_or_assign, erase por iterador.
    std::unordered_map<std::string, int> s;
    VERIFICAR(s.insert(std::make_pair(std::string("uno"), 1)).second);
    VERIFICAR(!s.insert(std::make_pair(std::string("uno"), 9)).second);
    VERIFICAR(s.emplace("dos", 2).second && !s.emplace("dos", 5).second);
    VERIFICAR(s["tres"] == 0 && s.size() == 3);
    s["tres"] += 3;
    VERIFICAR(s.at("tres") == 3 && s.at("uno") == 1);
    bool lanzo = false;
    try { (void)s.at("nada"); } catch (const std::out_of_range &) { lanzo = true; }
    VERIFICAR(lanzo);
    VERIFICAR(s.try_emplace("uno", 77).second == false && s["uno"] == 1);
    VERIFICAR(s.try_emplace("cuatro", 4).second && s["cuatro"] == 4);
    VERIFICAR(s.insert_or_assign("uno", 11).second == false && s["uno"] == 11);
    VERIFICAR(s.insert_or_assign("cinco", 5).second && s.size() == 5);
    auto it = s.find("dos");
    VERIFICAR(it != s.end() && it->first == "dos");
    it = s.erase(it);
    VERIFICAR(s.size() == 4 && s.count("dos") == 0);
    size_t n = 0;
    for (; it != s.end(); ++it) n++;
    VERIFICAR(n <= 4);
    const auto &cs = s;
    VERIFICAR(cs.at("uno") == 11 && cs.find("uno") != cs.end() && cs.contains("cinco") && !cs.contains("dos"));
    s.insert({{"a", 1}, {"b", 2}});
    VERIFICAR(s.size() == 6);

    // Cubos: reserve, rehash, factor de carga, iteración local, clear.
    std::unordered_map<int, int> g;
    g.reserve(500);
    size_t bc = g.bucket_count();
    VERIFICAR(bc >= 500);
    for (int i = 0; i < 500; i++) g[i] = i * 2;
    VERIFICAR(g.bucket_count() == bc);   // reserve evitó el crecimiento
    VERIFICAR(g.load_factor() <= g.max_load_factor());
    size_t tot = 0;
    for (size_t b = 0; b < g.bucket_count(); b++) {
        VERIFICAR(g.bucket_size(b) == (size_t)(std::distance(g.begin(b), g.end(b))));
        for (auto li = g.begin(b); li != g.end(b); ++li) { VERIFICAR(g.bucket(li->first) == b); tot++; }
    }
    VERIFICAR(tot == 500);
    g.rehash(5000);
    VERIFICAR(g.bucket_count() >= 5000 && g.size() == 500);
    for (int i = 0; i < 500; i++) VERIFICAR(g[i] == i * 2);
    g.max_load_factor(4.0f);
    g.rehash(1);
    VERIFICAR(g.bucket_count() < 500 && g.size() == 500 && g.at(499) == 998);
    g.clear();
    VERIFICAR(g.empty() && g.begin() == g.end());
    g[1] = 1;
    VERIFICAR(g.size() == 1);

    // Copia, movimiento, igualdad, swap; borrado de un rango y de todo.
    std::unordered_map<int, int> a{{1, 10}, {2, 20}, {3, 30}};
    std::unordered_map<int, int> b(a);
    VERIFICAR(a == b);
    b[2] = 99;
    VERIFICAR(a != b);
    std::unordered_map<int, int> c(std::move(b));
    VERIFICAR(b.empty() && c.size() == 3 && c[2] == 99);
    a.swap(c);
    VERIFICAR(a[2] == 99 && c[2] == 20);
    c = a;
    VERIFICAR(c == a);
    a.erase(a.begin(), a.end());
    VERIFICAR(a.empty() && c.size() == 3);

    // Hash malo: todo en una cadena.
    std::unordered_map<int, int, HashMalo> hm;
    for (int i = 0; i < 300; i++) hm[i] = i;
    for (int i = 0; i < 300; i += 2) hm.erase(i);
    VERIFICAR(hm.size() == 150 && hm.find(1) != hm.end() && hm.find(2) == hm.end());

    // Objetos con destructor y sin fugas.
    int base = vivos;
    {
        std::unordered_map<int, Cuenta> mc;
        for (int i = 0; i < 100; i++) mc.emplace(i, Cuenta(i));
        for (int i = 0; i < 100; i += 3) mc.erase(i);
        auto copia = mc;
        VERIFICAR(copia.size() == mc.size());
    }
    VERIFICAR(vivos == base);
    {   // excepción al construir un elemento: la tabla no pierde nada
        std::unordered_map<int, Lanza> ml;
        Lanza::cuantos = 100;
        ml.emplace(1, 1);
        Lanza::cuantos = 0;
        bool lz = false;
        try { ml.emplace(2, 2); } catch (int) { lz = true; }
        VERIFICAR(lz && ml.size() == 1);
    }

    // Claves puntero y de 64 bits.
    int x, y;
    std::unordered_map<int *, int> mp;
    mp[&x] = 1; mp[&y] = 2;
    VERIFICAR(mp[&x] == 1 && mp[&y] == 2);
    std::unordered_map<long long, int> ml64;
    ml64[1LL << 40] = 1; ml64[(1LL << 40) + 1] = 2;
    VERIFICAR(ml64.size() == 2 && ml64[1LL << 40] == 1);
}

static void prueba_unordered_multimap()
{
    std::unordered_multimap<int, int> m;
    for (int i = 0; i < 1000; i++) m.insert(std::make_pair(i % 10, i));
    VERIFICAR(m.size() == 1000 && m.count(3) == 100 && m.count(11) == 0);
    auto r = m.equal_range(4);
    size_t n = 0;
    for (auto i = r.first; i != r.second; ++i) { VERIFICAR(i->first == 4); n++; }
    VERIFICAR(n == 100);
    auto r2 = m.equal_range(77);
    VERIFICAR(r2.first == r2.second && r2.first == m.end());
    m.rehash(2000);
    VERIFICAR(m.count(7) == 100);
    VERIFICAR(m.erase(7) == 100 && m.count(7) == 0 && m.size() == 900);
    size_t tot = 0;
    for (auto &p : m) { VERIFICAR(p.first != 7); tot++; }
    VERIFICAR(tot == 900);
    std::unordered_multimap<int, int> a{{1, 1}, {1, 2}, {2, 3}}, b{{2, 3}, {1, 2}, {1, 1}}, c{{1, 1}, {1, 1}, {2, 3}};
    VERIFICAR(a == b && a != c);
    auto it = a.emplace(5, 5);
    VERIFICAR(it->first == 5 && a.size() == 4);
}

static void prueba_unordered_set()
{
    std::unordered_set<int> s;
    std::set<int> modelo;
    for (int i = 0; i < 20000; i++) {
        int k = azar() % 2000;
        if (azar() % 3) VERIFICAR(s.insert(k).second == modelo.insert(k).second);
        else VERIFICAR(s.erase(k) == modelo.erase(k));
    }
    VERIFICAR(s.size() == modelo.size());
    for (int k : modelo) VERIFICAR(s.count(k) == 1);
    size_t n = 0;
    for (int k : s) { VERIFICAR(modelo.count(k) == 1); n++; }
    VERIFICAR(n == modelo.size());
    std::unordered_set<std::string> t{"a", "bb", "ccc"};
    VERIFICAR(t.size() == 3 && t.count("bb") && !t.count("d") && !t.insert("a").second);
    t.erase(t.find("bb"));
    VERIFICAR(t.size() == 2 && t.find("bb") == t.end());
    std::unordered_set<std::string> u(t);
    VERIFICAR(u == t);
    u.emplace("zzz");
    VERIFICAR(u != t && u.size() == 3);
    std::vector<int> v{5, 6, 7, 5, 6};
    std::unordered_set<int> w(v.begin(), v.end());
    VERIFICAR(w.size() == 3);
    std::unordered_multiset<int> ms{1, 1, 2, 3, 3, 3};
    VERIFICAR(ms.size() == 6 && ms.count(3) == 3 && ms.erase(3) == 3 && ms.size() == 3);
    ms.insert(1);
    VERIFICAR(ms.count(1) == 3);
    std::unordered_set<double> d{0.5, -0.0, 0.0};
    VERIFICAR(d.size() == 2);
    // Un borrado dentro de un bucle (idioma habitual).
    std::unordered_set<int> p;
    for (int i = 0; i < 100; i++) p.insert(i);
    for (auto i = p.begin(); i != p.end();) { if (*i % 2) i = p.erase(i); else ++i; }
    VERIFICAR(p.size() == 50 && p.count(4) == 1 && p.count(5) == 0);
}

static void prueba_deque()
{
    std::deque<int> d;
    std::vector<int> modelo;
    VERIFICAR(d.empty() && d.begin() == d.end());
    for (int i = 0; i < 30000; i++) {
        int op = azar() % 8, v = azar();
        switch (op) {
        case 0: case 1: d.push_back(v); modelo.push_back(v); break;
        case 2: case 3: d.push_front(v); modelo.insert(modelo.begin(), v); break;
        case 4: if (!d.empty()) { d.pop_back(); modelo.pop_back(); } break;
        case 5: if (!d.empty()) { d.pop_front(); modelo.erase(modelo.begin()); } break;
        case 6: { size_t i2 = modelo.empty() ? 0 : azar() % (modelo.size() + 1);
                  d.insert(d.begin() + i2, v); modelo.insert(modelo.begin() + i2, v); break; }
        case 7: if (!d.empty()) { size_t i2 = azar() % modelo.size();
                  d.erase(d.begin() + i2); modelo.erase(modelo.begin() + i2); } break;
        }
        if (modelo.size() > 600) {   // se mantiene pequeño para que el modelo no se vuelva lento
            while (modelo.size() > 100) { d.pop_front(); modelo.erase(modelo.begin()); }
        }
        if (i % 500 == 0) {
            VERIFICAR(d.size() == modelo.size());
            bool igual = true;
            for (size_t k = 0; k < modelo.size(); k++) if (d[k] != modelo[k]) igual = false;
            VERIFICAR(igual);
        }
    }
    VERIFICAR(d.size() == modelo.size() && std::equal(d.begin(), d.end(), modelo.begin()));

    // Cruces de bloques: muchos elementos por cada extremo.
    std::deque<int> e;
    for (int i = 0; i < 5000; i++) { e.push_back(i); e.push_front(-i - 1); }
    VERIFICAR(e.size() == 10000 && e.front() == -5000 && e.back() == 4999 && e[5000] == 0 && e.at(4999) == -1);
    for (int i = 0; i < 4000; i++) { e.pop_front(); e.pop_back(); }
    VERIFICAR(e.size() == 2000 && e.front() == -1000 && e.back() == 999);
    e.clear();
    VERIFICAR(e.empty());
    e.push_front(1);
    VERIFICAR(e.size() == 1 && e.front() == 1 && e.back() == 1);
    // Cola: entrar por un lado y salir por el otro, sin que el mapa crezca sin parar.
    std::deque<int> q;
    for (int i = 0; i < 200000; i++) { q.push_back(i); if (i >= 10) { VERIFICAR(q.front() == i - 10); q.pop_front(); } }
    VERIFICAR(q.size() == 10);

    // Interfaz: iteradores, inversos, resize, assign, comparación, copia, move, swap, at.
    std::deque<int> a{1, 2, 3, 4, 5};
    int suma = 0;
    for (int x : a) suma += x;
    VERIFICAR(suma == 15);
    std::vector<int> inv = hacia_vector(a.rbegin(), a.rend());
    VERIFICAR(inv.size() == 5 && inv[0] == 5 && inv[4] == 1);
    VERIFICAR(a.end() - a.begin() == 5 && *(a.begin() + 2) == 3 && a.begin()[3] == 4);
    a.resize(7);
    VERIFICAR(a.size() == 7 && a[5] == 0 && a[6] == 0);
    a.resize(3);
    VERIFICAR(a.size() == 3 && a.back() == 3);
    std::deque<int> b(a);
    VERIFICAR(a == b && !(a < b) && a <= b);
    b.push_back(9);
    VERIFICAR(a != b && a < b && b > a);
    std::deque<int> c(std::move(b));
    VERIFICAR(b.empty() && c.size() == 4);
    a.swap(c);
    VERIFICAR(a.size() == 4 && c.size() == 3);
    a.assign(3, 8);
    VERIFICAR(a.size() == 3 && a[1] == 8);
    std::deque<int> rango(5, 1);
    a.insert(a.begin() + 1, rango.begin(), rango.end());
    VERIFICAR(a.size() == 8 && a[0] == 8 && a[1] == 1 && a[5] == 1 && a[6] == 8);
    a.erase(a.begin() + 1, a.begin() + 6);
    VERIFICAR(a.size() == 3 && a[1] == 8);
    bool lanzo = false;
    try { (void)a.at(3); } catch (const std::out_of_range &) { lanzo = true; }
    VERIFICAR(lanzo);
    std::deque<int> o{5, 3, 9, 1, 7};
    std::sort(o.begin(), o.end());
    VERIFICAR(o[0] == 1 && o[4] == 9 && ordenado(o.begin(), o.end()));
    VERIFICAR(std::find(o.begin(), o.end(), 7) - o.begin() == 3);
    // Copia entre extremos de tipos con destructor, y sin fugas.
    int base = vivos;
    {
        std::deque<Cuenta> dc;
        for (int i = 0; i < 1000; i++) { dc.push_back(Cuenta(i)); dc.emplace_front(-i); }
        std::deque<Cuenta> copia(dc);
        dc.erase(dc.begin() + 100, dc.begin() + 1900);
        VERIFICAR(dc.size() == 200 && copia.size() == 2000);
        dc.insert(dc.begin() + 50, Cuenta(5));
    }
    VERIFICAR(vivos == base);
    std::deque<std::string> ds{"x", "yy"};
    ds.push_front("w");
    VERIFICAR(ds.size() == 3 && ds[0] == "w" && ds[2] == "yy");
    std::deque<char> grande(100000, 'a');   // elementos de 1 byte: bloques de 512
    VERIFICAR(grande.size() == 100000 && grande[99999] == 'a');
    struct Gordo { char b[1000]; int k; };
    std::deque<Gordo> gordos;
    for (int i = 0; i < 50; i++) { Gordo g; g.k = i; gordos.push_front(g); }
    VERIFICAR(gordos.size() == 50 && gordos[0].k == 49 && gordos.back().k == 0);
}

static void prueba_queue()
{
    std::queue<int> q;
    VERIFICAR(q.empty());
    for (int i = 0; i < 100; i++) q.push(i);
    VERIFICAR(q.size() == 100 && q.front() == 0 && q.back() == 99);
    q.pop();
    VERIFICAR(q.front() == 1);
    std::queue<int> r(q);
    VERIFICAR(r == q);
    r.push(5);
    VERIFICAR(r != q && q < r);
    q.swap(r);
    VERIFICAR(q.size() == 100 && r.size() == 99);
    std::queue<std::string, std::deque<std::string>> s;
    s.emplace("a");
    s.push("b");
    VERIFICAR(s.size() == 2 && s.front() == "a" && s.back() == "b");
    std::queue<int, std::list<int>> *ql = nullptr;   // otro contenedor de base (solo se instancia el tipo)
    (void)ql;

    std::priority_queue<int> pq;
    VERIFICAR(pq.empty());
    std::vector<int> modelo;
    for (int i = 0; i < 5000; i++) {
        if (azar() % 3 || pq.empty()) { int v = azar() % 1000; pq.push(v); modelo.push_back(v); }
        else {
            std::sort(modelo.begin(), modelo.end());
            VERIFICAR(pq.top() == modelo.back());
            pq.pop();
            modelo.pop_back();
        }
    }
    VERIFICAR(pq.size() == modelo.size());
    std::sort(modelo.begin(), modelo.end());
    while (!pq.empty()) { VERIFICAR(pq.top() == modelo.back()); modelo.pop_back(); pq.pop(); }
    std::priority_queue<int, std::vector<int>, std::greater<int>> mn;
    for (int v : {5, 1, 4, 2, 3}) mn.push(v);
    VERIFICAR(mn.top() == 1);
    mn.pop();
    VERIFICAR(mn.top() == 2 && mn.size() == 4);
    std::vector<int> ini{3, 9, 2, 8};
    std::priority_queue<int> desde(std::less<int>(), ini);
    VERIFICAR(desde.top() == 9);
    std::priority_queue<int> rangop(ini.begin(), ini.end());
    VERIFICAR(rangop.size() == 4 && rangop.top() == 9);
    std::priority_queue<std::pair<int, std::string>> pp;
    pp.emplace(2, "dos");
    pp.emplace(7, "siete");
    VERIFICAR(pp.top().second == "siete");
    // Los algoritmos de montículo, sueltos.
    std::vector<int> h{4, 8, 1, 9, 3};
    std::make_heap(h.begin(), h.end());
    VERIFICAR(std::is_heap(h.begin(), h.end()) && h[0] == 9);
    std::sort_heap(h.begin(), h.end());
    VERIFICAR(h[0] == 1 && h[4] == 9);
}

static void prueba_array()
{
    std::array<int, 5> a = {1, 2, 3, 4, 5};
    VERIFICAR(a.size() == 5 && !a.empty() && a.front() == 1 && a.back() == 5 && a[2] == 3 && a.at(4) == 5);
    bool lanzo = false;
    try { (void)a.at(5); } catch (const std::out_of_range &) { lanzo = true; }
    VERIFICAR(lanzo);
    int s = 0;
    for (int x : a) s += x;
    VERIFICAR(s == 15);
    std::array<int, 5> b;
    b.fill(7);
    VERIFICAR(b[0] == 7 && b[4] == 7 && a != b);
    a.swap(b);
    VERIFICAR(a[0] == 7 && b[0] == 1);
    std::sort(b.rbegin(), b.rend());
    VERIFICAR(b[0] == 5 && b[4] == 1 && std::get<1>(b) == 4);
    VERIFICAR(b < a || b > a || b == a);
    std::array<std::string, 2> t = {"x", "y"};
    VERIFICAR(t[1] == "y" && t.data() == &t[0]);
    std::array<int, 0> vacio;
    VERIFICAR(vacio.empty() && vacio.size() == 0 && vacio.begin() == vacio.end());
    std::array<std::array<int, 2>, 2> m = {{{1, 2}, {3, 4}}};
    VERIFICAR(m[1][0] == 3);
    constexpr std::array<int, 3> c = {1, 2, 3};
    static_assert(c.size() == 3, "constexpr");
    VERIFICAR(c[2] == 3);
    std::array d{1, 2, 3};   // deducción (C++17)
    VERIFICAR(d.size() == 3);
}

static void prueba_bitset()
{
    std::bitset<10> b;
    VERIFICAR(b.none() && !b.any() && b.count() == 0 && b.size() == 10);
    b.set(3);
    b[5] = true;
    VERIFICAR(b.test(3) && b[5] && !b[4] && b.count() == 2);
    b.flip(3);
    VERIFICAR(!b.test(3) && b.count() == 1);
    b.set();
    VERIFICAR(b.all() && b.count() == 10 && b.to_ulong() == 1023);   // los bits sobrantes no cuentan
    b.reset(0);
    VERIFICAR(b.count() == 9 && b.to_ulong() == 1022);
    b.flip();
    VERIFICAR(b.count() == 1 && b.test(0));
    b.reset();
    VERIFICAR(b.none());
    bool lanzo = false;
    try { b.set(10); } catch (const std::out_of_range &) { lanzo = true; }
    VERIFICAR(lanzo);
    lanzo = false;
    try { (void)b.test(99); } catch (const std::out_of_range &) { lanzo = true; }
    VERIFICAR(lanzo);

    std::bitset<8> x(0xAA), y("01010101");
    VERIFICAR(x.to_string() == "10101010" && y.to_ulong() == 0x55);
    VERIFICAR((x & y).none() && (x | y).all() && (x ^ y).count() == 8 && (~x) == y);
    VERIFICAR((x << 1).to_ulong() == 0x54 && (x >> 1).to_ulong() == 0x55 && (x << 8).none());
    x <<= 4;
    VERIFICAR(x.to_ulong() == 0xA0);
    x |= y;
    VERIFICAR(x.to_ulong() == 0xF5);
    VERIFICAR(x != y && x == x);
    std::string s = std::bitset<4>(5).to_string('.', '#');
    VERIFICAR(s == ".#.#");
    std::bitset<4> t(std::string("1111000"), 3, 4);
    VERIFICAR(t.to_ulong() == 8);   // «1000»
    std::bitset<4> u(std::string("1011"));
    VERIFICAR(u.to_ulong() == 11);

    std::bitset<100> g;
    g.set(0).set(31).set(32).set(63).set(64).set(99);
    VERIFICAR(g.count() == 6);
    lanzo = false;
    try { (void)g.to_ulong(); } catch (const std::overflow_error &) { lanzo = true; }
    VERIFICAR(lanzo);
    g >>= 33;
    VERIFICAR(g.count() == 3 && g.test(30) && g.test(31) && g.test(66));
    g <<= 40;
    VERIFICAR(g.count() == 2 && g.test(70) && g.test(71));   // el 66 se sale por arriba
    std::bitset<64> w(0x123456789ABCDEF0ULL);
    VERIFICAR(w.to_ullong() == 0x123456789ABCDEF0ULL);
    std::bitset<1> uno;
    uno.set();
    VERIFICAR(uno.all() && uno.to_ulong() == 1);
    std::unordered_set<std::bitset<8>> hs;
    hs.insert(x); hs.insert(y); hs.insert(x);
    VERIFICAR(hs.size() == 2);
    std::bitset<70> grande;
    for (size_t i = 0; i < 70; i += 2) grande.set(i);
    VERIFICAR(grande.count() == 35 && (~grande).count() == 35);
}

static void prueba_forward_list()
{
    std::forward_list<int> l;
    VERIFICAR(l.empty() && l.begin() == l.end());
    for (int i = 5; i >= 1; i--) l.push_front(i);
    VERIFICAR(!l.empty() && l.front() == 1);
    int k = 1;
    for (int x : l) VERIFICAR(x == k++);
    VERIFICAR(std::distance(l.begin(), l.end()) == 5);
    auto it = l.begin();
    ++it;
    l.insert_after(it, 99);
    VERIFICAR(*std::next(l.begin(), 2) == 99);
    l.erase_after(it);
    VERIFICAR(*std::next(l.begin(), 2) == 3 && std::distance(l.begin(), l.end()) == 5);
    l.insert_after(l.before_begin(), {10, 11});
    VERIFICAR(l.front() == 10 && std::distance(l.begin(), l.end()) == 7);
    l.pop_front();
    l.pop_front();
    l.remove(3);
    VERIFICAR(std::distance(l.begin(), l.end()) == 4);
    l.remove_if([](int x) { return x % 2 == 0; });
    VERIFICAR(std::distance(l.begin(), l.end()) == 2 && l.front() == 1);
    l.reverse();
    VERIFICAR(l.front() == 5);

    std::forward_list<int> a{5, 3, 9, 1, 3, 7, 3};
    a.sort();
    std::vector<int> v = hacia_vector(a.begin(), a.end());
    VERIFICAR(v.size() == 7 && ordenado(v.begin(), v.end()) && v[0] == 1 && v[6] == 9);
    a.unique();
    VERIFICAR(std::distance(a.begin(), a.end()) == 5);
    a.sort(std::greater<int>());
    VERIFICAR(a.front() == 9);
    std::forward_list<int> b{2, 4, 6, 8};
    a.sort();
    b.sort();
    a.merge(b);
    VERIFICAR(b.empty() && std::distance(a.begin(), a.end()) == 9);
    std::vector<int> m = hacia_vector(a.begin(), a.end());
    VERIFICAR(ordenado(m.begin(), m.end()));
    std::forward_list<int> c{100, 200}, d{1, 2, 3};
    d.splice_after(d.begin(), c);
    VERIFICAR(c.empty() && std::distance(d.begin(), d.end()) == 5 && *std::next(d.begin()) == 100);
    std::forward_list<int> e{7, 8, 9};
    d.splice_after(d.before_begin(), e, e.begin());   // mueve el 8
    VERIFICAR(d.front() == 8 && std::distance(e.begin(), e.end()) == 2);
    std::forward_list<int> f{1, 2, 3, 4, 5}, g{0};
    g.splice_after(g.begin(), f, f.begin(), std::next(f.begin(), 4));   // mueve 2, 3 y 4 (el rango es abierto)
    VERIFICAR(std::distance(g.begin(), g.end()) == 4 && std::distance(f.begin(), f.end()) == 2);
    std::forward_list<int> h(f);
    VERIFICAR(h == f);
    h.push_front(0);
    VERIFICAR(h != f && !(f < h));
    h.resize(2);
    VERIFICAR(std::distance(h.begin(), h.end()) == 2);
    h.resize(4, 7);
    VERIFICAR(std::distance(h.begin(), h.end()) == 4 && *std::next(h.begin(), 3) == 7);
    h.assign(3, 1);
    VERIFICAR(std::distance(h.begin(), h.end()) == 3);
    std::forward_list<int> mv(std::move(h));
    VERIFICAR(h.empty() && !mv.empty());
    mv.swap(h);
    VERIFICAR(mv.empty() && !h.empty());
    h.clear();
    VERIFICAR(h.empty());
    int base = vivos;
    {
        std::forward_list<Cuenta> fc;
        for (int i = 0; i < 100; i++) fc.emplace_front(i);
        fc.sort();
        fc.remove(Cuenta(50));
        std::forward_list<Cuenta> copia(fc);
        VERIFICAR(std::distance(copia.begin(), copia.end()) == 99);
    }
    VERIFICAR(vivos == base);
    std::forward_list<std::string> fs{"b", "a"};
    fs.sort();
    VERIFICAR(fs.front() == "a");
    std::forward_list<int> grande;
    for (int i = 0; i < 100000; i++) grande.push_front(azar());
    grande.sort();
    VERIFICAR(ordenado(grande.begin(), grande.end()));
}

int main()
{
    prueba_unordered_map();
    prueba_unordered_multimap();
    prueba_unordered_set();
    prueba_deque();
    prueba_queue();
    prueba_array();
    prueba_bitset();
    prueba_forward_list();
    if (fallos) {
        printf("%d FALLOS de %d comprobaciones\n", fallos, comprobaciones);
        return 1;
    }
    printf("%d comprobaciones: todo bien\n", comprobaciones);
    return 0;
}

#ifdef __SAGUIOS__
// El punto de entrada de los programas del SaguiOS (userland/libsagui/inicio.asm).
extern "C" int principal(int, char **) { return main(); }
#endif
