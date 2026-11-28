# 149 - Reorganizar, agrupar y documentar la batería de pruebas

- **Estado:** prevista para la **v9** (mantenedor, 2026-11-28: «en la v9 también se hará la limpieza, readaptación y documentación de los tests»)
- **Prioridad:** media
- **Alta:** 2026-11-28

## Problema / motivación

La batería tiene más de 400 pruebas `tests/hNNN_*.py`, numeradas por orden de llegada y no por tema. Cada una arranca su propio
QEMU y casi todas empiezan por lo mismo: imagen, arranque y escritorio. La batería completa tarda mucho y, en paralelo, carga
tanto el PC que en WSL2 ha llegado a colgarlo. Además, es difícil saber qué pruebas tocan un componente («¿qué paso si cambio
libtls?») y algunas fallan por el entorno del anfitrión y no por SaguiOS: h417 sin `sdl2-config`, y h149 con un disco de prueba
que se quedó pequeño al crecer SAGUI-RAIZ. El mantenedor lo pidió el 2026-11-28.

## Propuesta

1. **Catálogo:** un índice (`tests/CATALOGO.md`, o metadatos en cada prueba: `# componentes: libtls, cipo`) con qué comprueba
   cada prueba, qué componentes toca, cuánto tarda y qué necesita del anfitrión (KVM, sonido, SDL2, datos de `input_share/`).
   Así se pueden elegir las pruebas por componente (`rodar_paralelo.py --componente libtls`).
2. **Agrupar:** varias comprobaciones cortas en un solo arranque. Por ejemplo, todas las de órdenes de terminal sin escritorio en
   una prueba que arranca una vez y lanza muchas órdenes, o las de GUI que solo abren una ventana y miran su registro. Las
   pruebas largas o destructivas (instalador, reinicios, audio) se quedan solas.
3. **Reutilizar la imagen:** las que usan las mismas opciones de `mkimagem.py` comparten la imagen ya generada (hoy cada una
   puede regenerarla).
4. **Comprobar el entorno antes:** que la prueba diga «falta sdl2-config» como **saltada**, no como fallo, y que los tamaños de
   disco de las pruebas se calculen a partir de la imagen real, no fijos.
5. **Niveles:** rápida (humo, menos de 5 min), por componente, y completa; que encajen con «pruebas por capa» (ramas: lo afectado;
   X.Y: completa).
6. **Documentar** en `docs/pruebas.md`: cómo se lanzan, los niveles, cómo escribir una prueba nueva y el reparto de carga
   (`tools/turno.sh`, `-j`).

## Historias de usuario

- **HU-149.1** Como mantenedor, quiero saber qué pruebas pasar cuando cambio un componente, sin adivinar por los nombres.
- **HU-149.2** Como mantenedor, quiero que la batería completa tarde mucho menos y cargue menos el PC.
- **HU-149.3** Como quien escribe una prueba, quiero una guía y una plantilla, para no repetir el arranque a mano.
- **HU-149.4** Como mantenedor, quiero que un fallo del anfitrión salga como «saltada (falta X)» y no como fallo de SaguiOS.

## Criterios de aceptación

- [ ] Cada prueba tiene sus componentes y requisitos anotados, y `rodar_paralelo.py` filtra por componente.
- [ ] La batería completa tarda al menos un 30 % menos con el mismo `-j` (medido antes y después).
- [ ] Ninguna comprobación se pierde al agrupar (recuento de `ok:` antes y después).
- [ ] `docs/pruebas.md` escrito, y decisión en `docs/decisoes.md`.

## Notas

- No tocar la batería mientras se compila (las dos usan `build/`): hacerlo por tandas en una copia aislada.
- Agrupar tiene un riesgo: un fallo temprano tapa los de después. Cada grupo debe seguir tras un fallo y listarlos todos.


## Añadido al planificarla para la v9 (2026-11-28)

- **Localizar por marcas de la serie, no por coordenadas fijas:** las pruebas que fallaron al cambiar la interfaz (h34 «Retirar», h60 menú del escritorio, h344, h428 con el realce del ratón) pasan a buscar el elemento por una línea de registro de la app.
- **Las inestables, con causa:** h133 (SMP), h474, h136 (datos vacíos tras un corte), h255 y h387 (dependen del `input_share` del árbol principal).
- **Comprobar la compilación en 64 bits del código genérico** (D541) dentro de la batería.
