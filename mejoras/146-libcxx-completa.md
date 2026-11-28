# 146 - Completar el C++ propio (`userland/libcxx/`)

- **Estado:** propuesta
- **Prioridad:** media
- **Alta:** 2026-11-28

## Problema / motivación

El runtime y la biblioteca estándar de C++ propios (`userland/libcxx/`, D228, desde OpenJazz) ya tienen lo básico: `string`,
`vector`, `map`, `set`, `list`, `stack`, `iostream`, `fstream`, `sstream`, `iomanip`, `memory`, `functional`, `algorithm`,
`numeric`, `iterator`, `chrono`, `ratio`, `tuple`, `type_traits`, `limits`, `stdexcept`, `exception`, `typeinfo` y las `c*` de la
libc, con excepciones y RTTI (`rt/`). Lo usan OpenJazz, DOSBox, Gearsystem, OpenTTD y Vanilla Conquer. El mantenedor pidió anotar
qué falta para que sea más completo (principio de 2026-11-13: los ports amplían lo que el sistema sabe compilar; meta de la v9.0:
compilar aplicaciones completas desde el propio SaguiOS).

## Propuesta (por tandas, de lo más usado a lo menos)

1. **Contenedores que faltan:** `<unordered_map>`, `<unordered_set>`, `<deque>`, `<queue>` (`queue`, `priority_queue`), `<array>`,
   `<bitset>`, `<forward_list>`. **HECHA (D520, rama `v8.5.8-libcxx-contenedores`)**: todos, con `std::hash`
   (enteros, punteros, reales, `string`), `unordered_multimap/multiset`, `push_heap`/`pop_heap`/`make_heap`/`sort_heap` y
   `reverse_iterator` comparable; prueba `tests/cxx_contenedores.cpp` + `tests/h520_libcxx_contenedores.py` (PC y dentro de
   SaguiOS, `/apps/testes/cxx_contenedores`). Pendiente de esta tanda: ninguno; sueltos vistos de paso en `<vector>`:
   constructor por rango de iteradores y `std::is_sorted`.
2. **Utilidades de C++17:** `<optional>`, `<variant>`, `<string_view>`, `<any>`, `<charconv>` (`to_chars`/`from_chars`), y las
   partes de `<algorithm>`/`<numeric>`/`<memory>` que falten (`make_unique`, `shared_ptr` con `weak_ptr`, `clamp`, `gcd`/`lcm`).
3. **Hilos:** `<thread>`, `<mutex>`, `<condition_variable>`, `<atomic>`, `<future>` básico, sobre los hilos del kernel y la capa
   `pthread` (D419); `thread_local`.
4. **Números y texto:** `<random>` (mt19937, distribuciones), `<regex>` (sobre la `regex` de la libsagui), `<complex>`,
   `<valarray>` si algún port lo pide; `std::to_string`/`stoi` completos.
5. **Sistema:** `<filesystem>` (sobre el VFS: rutas, `directory_iterator`, `exists`, `create_directories`), `<locale>` mínimo
   («C» y UTF-8).
6. **C++20 lo justo:** `<span>`, `<format>` (subconjunto), `<bit>`.

Cada tanda con pruebas de unidad en el anfitrión **y** dentro de SaguiOS (como las de `userland/libcxx` existentes), y un programa
de ejemplo en el curso o en `/apps`.

## Historias de usuario

- **HU-146.1** Como quien porta un programa en C++ (juego o herramienta), quiero `unordered_map`, `deque`, `queue`, `array` y
  `optional`, para no tener que reescribir el código o traer otra biblioteca.
- **HU-146.2** Como quien escribe programas para SaguiOS, quiero `std::thread`, `std::mutex` y `std::atomic`, para usar varios
  núcleos con el C++ estándar.
- **HU-146.3** Como quien porta herramientas, quiero `<filesystem>`, `<random>` y `<regex>`, para que el código moderno compile
  tal cual.
- **HU-146.4** Como mantenedor, quiero que cada cabecera nueva tenga pruebas y no aumente el tamaño de los programas que no la
  usan (todo en cabeceras o en objetos que el enlazador descarta).

## Criterios de aceptación

- [ ] Cada tanda compila un programa de prueba que usa todas sus cabeceras, dentro de SaguiOS y en el anfitrión.
- [ ] Algún port real deja de necesitar parches propios gracias a lo añadido (anotar cuál).
- [ ] Los programas que no usan lo nuevo no crecen (medir OpenJazz y Gearsystem antes y después).
- [ ] Decisión registrada en `docs/decisoes.md`.

## Notas

- 32 bits y memoria justa: preferir implementaciones pequeñas (sin plantillas que exploten el tamaño).
- `<thread>` depende de que los hilos de usuario vayan bien con SMP (ver D493 y la mejora 144): probarlo con `--smp`.
- Alternativa a valorar: traer `libc++` de LLVM (Apache-2.0 con excepción LLVM) recortada, en vez de escribirlo todo; más completo
  pero mucho más grande. Decisión pendiente del mantenedor.
