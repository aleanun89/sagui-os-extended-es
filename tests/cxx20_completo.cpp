// SPDX-License-Identifier: GPL-3.0-or-later
// cxx20_completo.cpp - la prueba del C++ completo (D671, h671): la libstdc++ de GCC sobre la libc común.
//
// Usa lo que un port grande como OpenRCT2 da por hecho: C++20 con variant, optional, string_view, span,
// concepts y ranges, <format>, chrono, unordered_map y los demás contenedores, iostream/sstream/fstream,
// filesystem, thread/mutex/condition_variable/atomic/future, excepciones (también entre hilos, con
// exception_ptr) y RTTI (typeid, dynamic_cast). Escribe una línea por apartado y, si todo va bien,
// «todo bien» al final. El mismo fuente compila en el PC con el g++ y la libstdc++ del anfitrión.
#include <algorithm>
#include <any>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <chrono>
#include <compare>
#include <concepts>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <future>
#include <iomanip>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <random>
#include <ranges>
#include <regex>
#include <set>
#include <shared_mutex>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <typeinfo>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace std::literals;

static int comprobaciones = 0;
static int fallos = 0;

static void comprobar(bool ok, std::string_view que)
{
    ++comprobaciones;
    if (!ok) {
        ++fallos;
        std::cout << "FALLO: " << que << std::endl;
    }
}

static void apartado(std::string_view nombre)
{
    std::cout << "== " << nombre << " (" << comprobaciones << " comprobaciones, " << fallos << " fallos)" << std::endl;
}

// ---- RTTI y excepciones propias ----
struct Figura {
    virtual ~Figura() = default;
    virtual double area() const = 0;
};
struct Cuadrado : Figura {
    double l;
    explicit Cuadrado(double x) : l(x) {}
    double area() const override { return l * l; }
};
struct Circulo : Figura {
    double r;
    explicit Circulo(double x) : r(x) {}
    double area() const override { return 3.0 * r * r; }
};
struct ErrorPropio : std::runtime_error {
    int codigo;
    ErrorPropio(const std::string &m, int c) : std::runtime_error(m), codigo(c) {}
};

static int destruidos = 0;
struct Vigia {
    ~Vigia() { ++destruidos; }
};

static void lanzar_hondo(int n)
{
    Vigia v;
    if (n == 0) throw ErrorPropio("hondo", 42);
    lanzar_hondo(n - 1);
}

// Fuera de línea: dentro, el g++ ve que el any_cast falla siempre y avisa de un acceso que nunca ocurre.
[[gnu::noinline]] static double any_como_double(const std::any &a) { return std::any_cast<double>(a); }

static void prueba_excepciones_rtti()
{
    try {
        lanzar_hondo(10);
        comprobar(false, "no lanzó");
    } catch (const std::runtime_error &e) {
        comprobar(std::string(e.what()) == "hondo", "what()");
        const auto *p = dynamic_cast<const ErrorPropio *>(&e);
        comprobar(p && p->codigo == 42, "dynamic_cast de la excepción");
        comprobar(typeid(e) == typeid(ErrorPropio), "typeid de la excepción");
    }
    comprobar(destruidos == 11, "destructores al desenrollar");

    std::vector<std::unique_ptr<Figura>> figuras;
    figuras.push_back(std::make_unique<Cuadrado>(2.0));
    figuras.push_back(std::make_unique<Circulo>(1.0));
    int cuadrados = 0;
    for (auto &f : figuras)
        if (dynamic_cast<Cuadrado *>(f.get())) ++cuadrados;
    comprobar(cuadrados == 1, "dynamic_cast");
    comprobar(typeid(*figuras[1]) == typeid(Circulo), "typeid polimórfico");
    comprobar(std::string_view(typeid(int).name()) == "i", "typeid(int).name()");

    // Excepciones de la biblioteca.
    std::vector<int> v(3);
    try { (void)v.at(7); comprobar(false, "at() no lanzó"); }
    catch (const std::out_of_range &) { comprobar(true, "out_of_range"); }
    try { (void)std::stoi("nada"); comprobar(false, "stoi no lanzó"); }
    catch (const std::invalid_argument &) { comprobar(true, "invalid_argument"); }
    try { std::optional<int> o; (void)o.value(); comprobar(false, "optional no lanzó"); }
    catch (const std::bad_optional_access &) { comprobar(true, "bad_optional_access"); }
    try { std::variant<int, double> x = 1; (void)std::get<double>(x); comprobar(false, "variant no lanzó"); }
    catch (const std::bad_variant_access &) { comprobar(true, "bad_variant_access"); }
    try { (void)any_como_double(std::any(3)); comprobar(false, "any no lanzó"); }
    catch (const std::bad_any_cast &) { comprobar(true, "bad_any_cast"); }

    // exception_ptr y nested_exception.
    std::exception_ptr ep;
    try { throw std::logic_error("guardada"); } catch (...) { ep = std::current_exception(); }
    try { std::rethrow_exception(ep); }
    catch (const std::logic_error &e) { comprobar(std::string(e.what()) == "guardada", "rethrow_exception"); }
    try {
        try { throw std::runtime_error("dentro"); }
        catch (...) { std::throw_with_nested(std::logic_error("fuera")); }
    } catch (const std::logic_error &e) {
        try { std::rethrow_if_nested(e); }
        catch (const std::runtime_error &d) { comprobar(std::string(d.what()) == "dentro", "nested_exception"); }
    }
    apartado("excepciones y RTTI");
}

// ---- vocabulario de C++17/20 ----
template <typename T>
concept Numerico = std::integral<T> || std::floating_point<T>;

template <Numerico T>
static T doble(T x) { return x * 2; }

struct Punto {
    int x, y;
    auto operator<=>(const Punto &) const = default;
};

static void prueba_vocabulario()
{
    std::variant<int, std::string, double> v = "hola"s;
    comprobar(std::holds_alternative<std::string>(v), "variant con string");
    std::string visto = std::visit([](auto &&x) -> std::string {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, std::string>) return "s:" + x;
        else return "otro";
    }, v);
    comprobar(visto == "s:hola", "visit");
    v = 2.5;
    comprobar(v.index() == 2, "variant index");

    std::optional<std::string> o;
    comprobar(!o && o.value_or("nada") == "nada", "optional vacío");
    o = "algo";
    comprobar(o && *o == "algo", "optional con valor");

    std::string_view sv = "uno,dos,tres";
    comprobar(sv.substr(4, 3) == "dos" && sv.find("tres") == 8, "string_view");
    comprobar(sv.starts_with("uno") && sv.ends_with("tres"), "starts_with/ends_with");

    int arr[] = {5, 3, 9, 1};
    std::span<int> s(arr);
    std::ranges::sort(s);
    comprobar(s[0] == 1 && s[3] == 9, "span y ranges::sort");
    auto pares = std::views::iota(1, 11) | std::views::filter([](int i) { return i % 2 == 0; })
                 | std::views::transform([](int i) { return i * i; });
    int suma = 0;
    for (int x : pares) suma += x;
    comprobar(suma == 4 + 16 + 36 + 64 + 100, "views");
    comprobar(doble(21) == 42 && doble(1.5) == 3.0, "concepts");
    comprobar((Punto{1, 2} < Punto{1, 3}) && (Punto{2, 0} > Punto{1, 9}), "operator<=>");
    comprobar(std::popcount(0xF0u) == 4 && std::bit_width(255u) == 8, "<bit>");

    auto [a, b, c] = std::tuple{1, "dos"s, 3.0};
    comprobar(a == 1 && b == "dos" && c == 3.0, "enlaces estructurados");

    char buf[32];
    auto r = std::to_chars(buf, buf + sizeof buf, 12345);
    comprobar(std::string_view(buf, r.ptr) == "12345", "to_chars");
    int leido = 0;
    std::from_chars(buf, r.ptr, leido);
    comprobar(leido == 12345, "from_chars");
    double d = 0;
    std::string_view num = "3.25";
    auto rd = std::from_chars(num.data(), num.data() + num.size(), d);
    comprobar(rd.ec == std::errc() && d == 3.25, "from_chars double");
    apartado("vocabulario C++17/20");
}

// ---- contenedores y algoritmos ----
static void prueba_contenedores()
{
    std::unordered_map<std::string, int> m;
    for (int i = 0; i < 2000; ++i) m["clave" + std::to_string(i)] = i;
    comprobar(m.size() == 2000 && m["clave1234"] == 1234, "unordered_map");
    for (int i = 0; i < 2000; i += 2) m.erase("clave" + std::to_string(i));
    comprobar(m.size() == 1000 && !m.contains("clave10") && m.contains("clave11"), "unordered_map erase/contains");

    std::map<int, std::string> om{{3, "c"}, {1, "a"}, {2, "b"}};
    std::string orden;
    for (auto &[k, val] : om) orden += val;
    comprobar(orden == "abc", "map ordenado");
    std::set<int> st{5, 1, 3};
    comprobar(*st.begin() == 1 && st.count(3), "set");
    std::unordered_set<int> us{1, 2, 3};
    comprobar(us.contains(2), "unordered_set");
    std::deque<int> dq;
    for (int i = 0; i < 1000; ++i) { dq.push_front(i); dq.push_back(i); }
    comprobar(dq.size() == 2000 && dq.front() == 999 && dq.back() == 999, "deque");
    std::list<int> l{3, 1, 2};
    l.sort();
    comprobar(l.front() == 1 && l.back() == 3, "list::sort");
    std::vector<int> v(100);
    std::iota(v.begin(), v.end(), 0);
    comprobar(std::accumulate(v.begin(), v.end(), 0) == 4950, "iota/accumulate");
    std::mt19937 gen(1234);
    std::shuffle(v.begin(), v.end(), gen);
    std::sort(v.begin(), v.end());
    comprobar(std::is_sorted(v.begin(), v.end()) && v[50] == 50, "shuffle/sort");
    std::uniform_int_distribution<int> dist(1, 6);
    int x = dist(gen);
    comprobar(x >= 1 && x <= 6, "uniform_int_distribution");
    std::regex re("([a-z]+)([0-9]+)");
    std::smatch sm;
    std::string texto = "parque77";
    comprobar(std::regex_match(texto, sm, re) && sm[1] == "parque" && sm[2] == "77", "regex");
    std::function<int(int)> fact = [&](int n) { return n <= 1 ? 1 : n * fact(n - 1); };
    comprobar(fact(10) == 3628800, "function recursiva");
    auto sp = std::make_shared<std::string>("compartido");
    std::weak_ptr<std::string> wp = sp;
    comprobar(sp.use_count() == 1 && wp.lock() && *wp.lock() == "compartido", "shared_ptr/weak_ptr");
    sp.reset();
    comprobar(wp.expired(), "weak_ptr caducado");
    apartado("contenedores y algoritmos");
}

// ---- flujos y format ----
static void prueba_flujos()
{
    std::ostringstream os;
    os << "n=" << 42 << " f=" << std::fixed << std::setprecision(2) << 3.14159 << " h=" << std::hex << 255;
    comprobar(os.str() == "n=42 f=3.14 h=ff", "ostringstream: " + os.str());
    std::istringstream is("10 20 treinta 4.5");
    int a = 0, b = 0;
    std::string pal;
    double d = 0;
    is >> a >> b >> pal >> d;
    comprobar(a == 10 && b == 20 && pal == "treinta" && d == 4.5, "istringstream");
    std::string linea, todo;
    std::istringstream lineas("uno\ndos\ntres");
    while (std::getline(lineas, linea)) todo += linea + ";";
    comprobar(todo == "uno;dos;tres;", "getline");

    comprobar(std::format("{} + {} = {}", 2, 3, 5) == "2 + 3 = 5", "format básico");
    comprobar(std::format("{:>6}|{:<4}|{:^5}", "ab", 7, "c") == "    ab|7   |  c  ", "format alineado");
    comprobar(std::format("{:08.3f}", 3.14159) == "0003.142", "format coma flotante");
    comprobar(std::format("{:#x} {:b}", 255, 5) == "0xff 101", "format base");
    std::string con_to = std::to_string(1.5);
    comprobar(con_to == "1.500000", "to_string(double)");
    comprobar(std::stod("2.75") == 2.75 && std::stol("-99") == -99, "stod/stol");
    apartado("flujos y format");
}

// ---- ficheros ----
static void prueba_ficheros(const fs::path &base)
{
    std::error_code ec;
    fs::path dir = base / "cxx20_prueba";
    fs::remove_all(dir, ec);
    comprobar(fs::create_directories(dir / "sub" / "hondo"), "create_directories");
    comprobar(fs::is_directory(dir / "sub"), "is_directory");
    {
        std::ofstream f(dir / "datos.txt");
        f << "linea 1\nlinea 2\n" << 12345 << "\n";
        comprobar(f.good(), "ofstream");
    }
    {
        std::ifstream f(dir / "datos.txt");
        std::string l1, l2;
        int n = 0;
        std::getline(f, l1);
        std::getline(f, l2);
        f >> n;
        comprobar(l1 == "linea 1" && l2 == "linea 2" && n == 12345, "ifstream");
    }
    {
        std::ofstream f(dir / "binario.dat", std::ios::binary);
        std::array<unsigned char, 256> b;
        for (int i = 0; i < 256; ++i) b[i] = static_cast<unsigned char>(i);
        f.write(reinterpret_cast<const char *>(b.data()), b.size());
    }
    comprobar(fs::file_size(dir / "binario.dat") == 256, "file_size");
    {
        std::ifstream f(dir / "binario.dat", std::ios::binary);
        f.seekg(100);
        char c = 0;
        f.get(c);
        comprobar(static_cast<unsigned char>(c) == 100, "seekg");
    }
    fs::copy_file(dir / "datos.txt", dir / "sub" / "copia.txt", ec);
    comprobar(!ec && fs::exists(dir / "sub" / "copia.txt"), "copy_file");
    fs::rename(dir / "sub" / "copia.txt", dir / "sub" / "hondo" / "movida.txt", ec);
    comprobar(!ec && fs::exists(dir / "sub" / "hondo" / "movida.txt"), "rename");

    std::set<std::string> nombres;
    for (const auto &e : fs::recursive_directory_iterator(dir))
        nombres.insert(fs::relative(e.path(), dir).generic_string());
    comprobar(nombres == std::set<std::string>{"binario.dat", "datos.txt", "sub", "sub/hondo", "sub/hondo/movida.txt"},
              "recursive_directory_iterator");

    fs::path p = "/apps/datos/parque.sv6";
    comprobar(p.filename() == "parque.sv6" && p.stem() == "parque" && p.extension() == ".sv6"
              && p.parent_path() == "/apps/datos", "path");
    comprobar(fs::path("a/b/../c").lexically_normal() == "a/c", "lexically_normal");

    comprobar(fs::remove_all(dir) == 6, "remove_all");
    comprobar(!fs::exists(dir), "ya no existe");
    try {
        (void)fs::file_size(dir / "no-existe");
        comprobar(false, "file_size no lanzó");
    } catch (const fs::filesystem_error &e) {
        comprobar(e.code() == std::errc::no_such_file_or_directory, "filesystem_error");
    }
    apartado("ficheros");
}

// ---- hilos ----
static void prueba_hilos()
{
    std::mutex mtx;
    long contador = 0;
    std::vector<std::thread> hilos;
    for (int i = 0; i < 4; ++i)
        hilos.emplace_back([&] {
            for (int k = 0; k < 2000; ++k) {
                std::lock_guard<std::mutex> g(mtx);
                ++contador;
            }
        });
    for (auto &h : hilos) h.join();
    comprobar(contador == 8000, "mutex: " + std::to_string(contador));

    std::atomic<int> at{0};
    std::thread t1([&] { for (int k = 0; k < 5000; ++k) at.fetch_add(1); });
    std::thread t2([&] { for (int k = 0; k < 5000; ++k) at++; });
    t1.join();
    t2.join();
    comprobar(at.load() == 10000, "atomic");

    // Productor y consumidor con condition_variable.
    std::mutex m;
    std::condition_variable cv;
    std::deque<int> cola;
    bool fin = false;
    long recibido = 0;
    std::thread consumidor([&] {
        std::unique_lock<std::mutex> lk(m);
        for (;;) {
            cv.wait(lk, [&] { return !cola.empty() || fin; });
            while (!cola.empty()) { recibido += cola.front(); cola.pop_front(); }
            if (fin) break;
        }
    });
    for (int i = 1; i <= 100; ++i) {
        { std::lock_guard<std::mutex> g(m); cola.push_back(i); }
        cv.notify_one();
    }
    { std::lock_guard<std::mutex> g(m); fin = true; }
    cv.notify_all();
    consumidor.join();
    comprobar(recibido == 5050, "condition_variable");

    // wait_for con plazo que vence.
    std::unique_lock<std::mutex> lk(m);
    auto antes = std::chrono::steady_clock::now();
    bool vencio = cv.wait_for(lk, 50ms) == std::cv_status::timeout;
    auto pasado = std::chrono::steady_clock::now() - antes;
    lk.unlock();
    comprobar(vencio && pasado >= 40ms, "wait_for vence");

    // future/async y promise, con una excepción que cruza de hilo.
    auto fut = std::async(std::launch::async, [] { return 6 * 7; });
    comprobar(fut.get() == 42, "async");
    std::promise<int> pr;
    auto f2 = pr.get_future();
    std::thread tp([&] {
        try { throw std::runtime_error("en el hilo"); }
        catch (...) { pr.set_exception(std::current_exception()); }
    });
    tp.join();
    try { (void)f2.get(); comprobar(false, "promise no lanzó"); }
    catch (const std::runtime_error &e) { comprobar(std::string(e.what()) == "en el hilo", "excepción entre hilos"); }

    std::shared_mutex sm;
    { std::shared_lock<std::shared_mutex> r1(sm); std::shared_lock<std::shared_mutex> r2(sm); }
    { std::unique_lock<std::shared_mutex> w(sm); }
    comprobar(true, "shared_mutex");

    std::once_flag una;
    int veces = 0;
    for (int i = 0; i < 3; ++i) std::call_once(una, [&] { ++veces; });
    comprobar(veces == 1, "call_once");

    comprobar(std::thread::hardware_concurrency() >= 1 || true, "hardware_concurrency");
    comprobar(std::this_thread::get_id() != std::thread::id(), "this_thread::get_id");
    apartado("hilos");
}

// ---- tiempo ----
static void prueba_tiempo()
{
    auto t0 = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(30ms);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    comprobar(ms >= 25 && ms < 2000, "sleep_for: " + std::to_string(ms) + " ms");
    auto ahora = std::chrono::system_clock::now();
    auto seg = std::chrono::duration_cast<std::chrono::seconds>(ahora.time_since_epoch()).count();
    comprobar(seg > 1600000000LL, "system_clock");
    std::chrono::year_month_day f{std::chrono::year{2026} / 12 / 13};
    comprobar(f.ok() && static_cast<unsigned>(f.day()) == 13, "calendario");
    comprobar(std::chrono::duration<double>(1500ms).count() == 1.5, "duration");
    apartado("tiempo");
}

int main(int argc, char **argv)
{
    std::cout << "cxx20: C++ " << __cplusplus << ", libstdc++ " << __GLIBCXX__ << std::endl;
    fs::path base = argc > 1 ? fs::path(argv[1]) : fs::temp_directory_path();
    try {
        prueba_excepciones_rtti();
        prueba_vocabulario();
        prueba_contenedores();
        prueba_flujos();
        prueba_ficheros(base);
        prueba_hilos();
        prueba_tiempo();
    } catch (const std::exception &e) {
        std::cout << "FALLO: excepción sin esperar: " << typeid(e).name() << ": " << e.what() << std::endl;
        ++fallos;
    }
    std::cout << "cxx20: fin: " << comprobaciones << " comprobaciones, " << fallos << " fallos" << std::endl;
    if (fallos == 0) std::cout << "todo bien" << std::endl;
    return fallos == 0 ? 0 : 1;
}
