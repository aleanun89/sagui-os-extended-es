# Cómo se trabaja en SaguiOS

Esta página es para quien llega al proyecto. Explica cómo se organiza el trabajo (ramas, decisiones, fichas de
mejora, pruebas, máquinas reales, agentes de IA y publicación) y dónde está cada cosa. No sustituye a los
documentos de detalle, a los que enlaza. Para las pruebas en concreto, ver [`pruebas.md`](pruebas.md).

## 1. Qué es el proyecto

SaguiOS-Extended es un sistema operativo escrito en C y ensamblador, con su propio cargador de arranque
en dos etapas, su kernel, su terminal y sus programas. Arranca desde BIOS y desde UEFI, se graba en un
pendrive o un disco y se distribuye bajo **GPL v3**. Cada versión tiene su número (`vX.Y`), el nombre y el
número están en `kernel/inc/versao.h` (D101), y cada decisión de diseño está explicada en
[`decisoes.md`](decisoes.md).

## 2. `main` como integración y copias aisladas por característica

- **`main` es la integración.** Es el árbol principal (`miniOS_master`), con sus cambios ya probados y sin
  cambios sin confirmar. No se trabaja directamente en él.
- **Cada característica tiene su rama y su copia.** Una copia es una carpeta `../miniOS_master_os_<característica>`
  con su propia rama `vX.Y.Z-<característica>` y su propio `build/`. Se crea con:

  ```bash
  tools/criar-os.sh <característica> [rama_base] [nombre_rama]
  ```

  La copia se hace con `git worktree`, así que comparte el historial con el repositorio principal. Para ver
  dónde está cada rama: `git worktree list`. Para retirar una copia: `git worktree remove ../miniOS_master_os_<x>`.
- **Por qué copias y no una sola carpeta.** Dos características no pisan los fuentes ni las imágenes de
  la otra, y las herramientas de cada una siguen funcionando mientras la otra no está lista. Cada copia compila
  a su propio `build/`.
- **Reglas que evitan accidentes** (AGENTS.md): no usar `git stash` para probar cambios (dañó los objetos del
  userland en una ocasión; se usan ramas o copias). Las fuentes de NetSurf de una copia se enlazan a las del
  árbol principal con un `ln` **solo dentro de la copia**: ejecutado en `main` borra las fuentes (`tools/netsurf_fuentes.sh`
  las recupera).

## 3. Decisiones numeradas (`docs/decisoes.md`)

Cada decisión de diseño tiene un número **D###** (ahora hay más de 490) y está en
[`docs/decisoes.md`](decisoes.md), en orden numérico. El encabezado indica el número, el título, la fecha y la
versión o rama donde se tomó; el cuerpo suele tener **Problema** (qué no funcionaba o qué faltaba) y
**Decisión** (qué se hizo y por qué). Las pruebas llevan el número de la decisión que comprueban
(`h101_sagui_gl_v6.py` prueba D130).

Para decidir algo nuevo, se busca antes si ya hay una decisión sobre el tema (`grep -n` en `docs/decisoes.md`)
y, si no la hay, se usa el siguiente número libre.

## 4. Fichas de mejora (`mejoras/`) e historias

- **`mejoras/NNN-nombre-corto.md`**: una mejora por fichero, numerada en orden de alta. El índice con su estado
  y su prioridad está en [`mejoras/README.md`](../mejoras/README.md). Para crear una, se copia
  [`mejoras/_plantilla.md`](../mejoras/_plantilla.md), que tiene cuatro secciones: **Problema / motivación**,
  **Propuesta**, **Criterios de aceptación** y **Notas**.
- **Estados** de una mejora: `propuesta` (idea sin decidir), `aprobada` (decidido hacerla), `en curso`
  (alguien trabaja en ella), `hecha` (terminada y con las pruebas pasando) y `descartada` (con el motivo en la ficha).
- **Historias**: [`docs/historias/`](historias/) tiene una página por historia (`H01.md`, `B1.md`...) con la
  fase, el objetivo, el **criterio de aceptación** y el resultado. Cuando el criterio se cumple, el resultado
  se anota en la página.
- Un criterio de aceptación es algo que se puede comprobar: «`discos` muestra el disco y sus particiones sin
  montar ni escribir», no «mejorar el disco».

## 5. Roadmap y decisiones: GitHub Discussions e Issues

- **El roadmap y las decisiones pendientes viven en GitHub Discussions.** La discusión #4 (Announcements) es
  el resumen del roadmap. Cada versión próxima tiene su discusión en la categoría «General» con sus contenidos
  y las **decisiones pendientes como preguntas con opciones**; el mantenedor contesta allí.
- **La fuente de verdad sigue siendo el repositorio.** Lo decidido en una discusión se pasa a
  [`ROADMAP.md`](ROADMAP.md) y a `decisoes.md`. Al publicar una versión, se actualiza la #4.
- **Tablas de soporte**: [`gpus.md`](gpus.md) (GPU por familia y versión) y [`arquitecturas.md`](arquitecturas.md)
  cambian a menudo. Quien cambie el soporte de una GPU o una arquitectura actualiza la tabla en el mismo commit;
  las discusiones de GPU y de arquitecturas se sincronizan después.
- **Issues** para fallos y tareas concretas, con una etiqueta de la máquina afectada y los resultados de las
  pruebas como comentarios. Antes de abrir una, se busca si ya existe. No se cierran las del mantenedor sin
  que lo pida.
- **Capturas en las discusiones**: se enlazan desde `docs/capturas/` de la rama, y solo las hechas con datos
  sintéticos o libres (nunca con datos de juegos comerciales).
- **Datos que no se publican**: números de serie, direcciones MAC, IP públicas, tokens. El token de los
  agentes está fuera de git y solo se usa con `tools/gh-agentes.sh`.

## 6. El ciclo: rama, pruebas, integración, batería, versión, imagen

1. **Rama**: se crea la copia con `tools/criar-os.sh` y se desarrolla ahí. Los commits son pequeños y frecuentes,
   y se suben a GitHub antes de media hora de trabajo. Los mensajes de commit van en español.
2. **Pruebas de lo afectado**: compilar con `make` y lanzar solo las pruebas del cambio (`python3 tests/hNNN_*.py`).
   Si el build falla, no se prueba nada (`make && python3 tests/...`). Ver [`pruebas.md`](pruebas.md).
3. **Integración en `main`**: la rama se fusiona cuando sus pruebas pasan y el cambio está revisado.
4. **Batería**: en `main`, la batería completa con `tests/rodar_paralelo.py`, con los límites de carga de la sección 9.
   Las versiones X.Y pasan la batería completa en `main`; las de corrección X.Y.Z, lo afectado y las pruebas generales.
5. **Versión**: se marca la versión en `kernel/inc/versao.h`, las notas de la versión
   van en su discusión de GitHub.
6. **Imagen**: `make` genera la imagen de pendrive y de disco (`build/saguios.img`), `make iso` el CD y
   `make vdi` la de VirtualBox; las variantes se sacan con `make variantes`. Las imágenes no van a git: `entrega/`
   guarda solo las sumas de comprobación y `VERSION.txt`, y las imágenes van a la **GitHub Release** de la
   etiqueta (ver [`imagenes.md`](imagenes.md) y [`compilar_versiones.md`](../compilar_versiones.md)).

## 7. Probar en máquinas reales

QEMU y la batería no bastan para el arranque y la CPU: el TCG no comprueba límites de segmento ni
`CR4.OSFXSR`, así que lo de arranque y CPU se prueba también con KVM y, si hace falta, en la máquina física
(AGENTS.md). Las pruebas en máquinas reales tienen tres herramientas:

- **Kernel de prueba** (D392, `h396_arranque_prueba.py`): el comando `arranque` prepara un kernel nuevo sin
  regrabar el disco. `arranque probar` lo arranca **una sola vez** (como `grub-reboot`); si se cuelga, el siguiente
  arranque vuelve al kernel bueno. `arranque confirmar` lo deja fijo y `arranque cancelar` anula la prueba.
  Así no hace falta estar delante de la máquina para recuperarla.
- **Depuración por SSH** (D418, [`debug-ssh.md`](debug-ssh.md)): `make debug_variantes` deja imágenes de
  depuración con la clave del PC y `sshd` ya arrancado. Son solo para probar: su `VERSION.txt` dice «no distribuir».
- **DEBUG-APP** (D362, [`debug-app.md`](debug-app.md)): depuración remota de la aplicación con un código.
- **Informes de compatibilidad**: `infopc --informe` genera el informe de una máquina para enviarlo, y la tabla de máquinas probadas está en [`compatibilidad.md`](compatibilidad.md).

Un fallo de hardware real se anota con la máquina, la versión y la salida (`dmesg`, la pantalla), y se
abre como Issue con su etiqueta.

## 8. Los agentes de IA y sus papeles

El proyecto usa agentes de IA para tareas acotadas. Cada uno tiene un papel y un modelo distinto. Los que
usa el proyecto son:

| Agente | Papel |
| --- | --- |
| `trabajador-haiku` | Tareas mecánicas y bien acotadas: traducir comentarios (D096), redactar o actualizar documentación y fichas de `mejoras/`, mantener las traducciones del README, adaptar pruebas por cambios mecánicos. **No se usa para código del kernel ni drivers.** |
| `trabajador-sonnet` | Desarrollo acotado con objetivo medible y pruebas en QEMU: programas de usuario, bibliotecas, formatos, utilidades y fusiones de ramas con pruebas. |
| `trabajador-opus` | Trabajo delicado o de diseño y la opción por defecto ante la duda: núcleo (memoria, planificador, procesos, VFS, arranque), drivers complejos, seguridad y criptografía, compiladores y depuración en hardware real. |
| `ejecutor-pruebas` | Ejecuta la batería (o una selección) sobre una rama, repite sin KVM lo que falle con KVM y resume los fallos con sus líneas del log. **No modifica código.** |
| `especialista-drivers` | Desarrollo de drivers para hardware real (sobre todo GPU). **Solo con autorización expresa del mantenedor en esa conversación**, y el modelo lo elige el mantenedor al lanzarlo. |
| `depurador-drivers` | Pruebas y corrección de fallos de esos drivers en máquinas reales. **Solo con autorización expresa**; la revisión y la corrección las hace siempre Opus. |

Los agentes trabajan con las mismas reglas que las personas: rama propia, commits pequeños, pruebas antes de
integrar y sin publicar nada. Antes de lanzar un trabajo grande conviene acotarlo con un objetivo cerrado y
con pocos agentes a la vez (AGENTS.md, «La carga es la suma de todo»).

## 9. Turnos de carga en la máquina

Compilar y probar en QEMU consume mucha CPU y memoria. En WSL2 la suma de todo lo que corre a la vez puede
colgar o reiniciar el PC (ocurrió el 2026-11-12). Por eso:

- Como mucho **2 agentes a la vez** compilan o prueban en QEMU en un PC normal; el resto escribe código y espera
  (AGENTS.md). En el PC principal del mantenedor el límite es mayor, según su configuración.
- `tools/turno.sh ORDEN` ejecuta la orden cuando hay un turno libre. Con `SAGUI_TURNOS` se fija el número de
  turnos; `PRIORIDAD=1` permite usar el último, reservado a lo urgente. Ver [`pruebas.md`](pruebas.md), sección 2.
- Mientras corre la **batería completa** no empieza ninguna compilación ni prueba (el coordinador crea
  `bateria.lock`). Antes de una batería larga, todo se confirma y se sube, por si el PC se reinicia.
- Si hay que parar algo, se para por PID, nunca con `pkill -f` ni `pgrep -f` que coincidan con la propia shell.

## 10. Codificación de los ficheros

El proyecto mezcla UTF-8 e ISO-8859-1, así que antes de tocar un fichero hay que saber cuál es:

- **UTF-8**: todo el userland, los `docs/*.md`, las pruebas `tests/*.py`, las herramientas
  `tools/*.py`, las fichas `mejoras/*.md` y el kernel de la GUI (`arte.c`, `barra.c`).
- **ISO-8859-1**: ninguno por ahora. `userland/programas/arquivos.c` pasó a UTF-8 en la v8.5.5.2 (D420).
- **`userland/programas/cipo.c`** es UTF-8 salvo unas líneas sueltas en Latin-1 en `main`: se comprueba antes de parchear.

El código del userland se compila con `-finput-charset=UTF-8 -fexec-charset=ISO-8859-1`: el código fuente va en
UTF-8 y los textos de la interfaz salen en Latin-1, que es lo que espera el terminal. Los comentarios van en
**español** (D096). Los identificadores y los nombres de fichero conservan los nombres del proyecto
(«sagui», `saguios.img`), como indica [`CONTINUAR.md`](CONTINUAR.md).

Antes de compilar, se busca si ha entrado algún carácter de otro alfabeto en lo tocado:

```bash
git diff | grep -nP '[\x{0370}-\x{03FF}\x{0400}-\x{04FF}\x{3000}-\x{9FFF}]'
```

Al parchear un fichero, se lee y se escribe con su propia codificación.

## 11. Código de terceros y licencias

SaguiOS es GPL v3, y el código que no es propio tiene reglas estrictas: se usa solo en dos excepciones
aprobadas, **D034** (MicroPython dentro de SaguiOS, con una excepción a la regla de autoría) y **D073**
(drivers de Linux, Mesa y linux-firmware, aislados en `kernel/terceros/`). Todo lo de terceros se registra en
[`terceros.md`](terceros.md) con su origen y su licencia. La auditoría de licencias está en la prueba `h81_licencias`
y el detalle en [`licencia.md`](licencia.md).

## 12. Publicación: repositorio privado y público (D260)

Hay **dos repositorios**:

- **De trabajo**, privado: todo el historial, las notas internas y los informes de las máquinas. Aquí se desarrolla.
- **Público**, con historial limpio: solo lo que cumple la GPL v3, sin binarios. Cada publicación es **un commit
  nuevo** «Publicación vX.Y» con su etiqueta, y los binarios van a la GitHub Release. Nunca se reescribe el
  historial público: un error se corrige con una publicación nueva.

La publicación se hace con `tools/publicar.sh preparar` y `tools/publicar.sh subir` ([`publicar.md`](publicar.md)).
Lo que no se publica está en `tools/publicar-excluir.txt`. **Ningún agente publica ni hace push al público sin
la orden explícita del mantenedor en esa conversación** (AGENTS.md, «Repositorio público»).

Las traducciones del README siguen la misma disciplina: `README.md` es la fuente, `README_PT.md` y `README_EN.md`
las siguen, y `python3 tools/readme_sincronia.py` dice si alguna va por detrás. Antes de publicar una versión
ese comando tiene que salir con 0.

## 13. Para empezar

1. Leer [`CONTINUAR.md`](CONTINUAR.md) (estado, ramas a medias, pruebas pendientes) y el roadmap en
   [`ROADMAP.md`](ROADMAP.md) o la discusión #4.
2. Leer [`decisoes.md`](decisoes.md) por el tema que toque, y la ficha de la mejora si existe.
3. Crear la copia con `tools/criar-os.sh`, compilar con `make` y probar lo afectado con [`pruebas.md`](pruebas.md).
4. Subir la rama con commits pequeños y pedir la integración cuando las pruebas pasen.
