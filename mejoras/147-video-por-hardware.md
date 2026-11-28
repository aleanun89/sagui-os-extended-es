# 147 - SaguiVA: decodificación y codificación de vídeo por hardware (como VA-API en Linux y FreeBSD)

- **Estado:** idea (a futuro)
- **Prioridad:** media
- **Alta:** 2026-11-28

## Problema / motivación

El FFmpeg de SaguiOS (D458) decodifica y codifica todo por la CPU, en C y sin ensamblador. En los PC de la época que más nos
interesan, un H.264 a 1080p no llega a tiempo real; en los modernos gasta CPU y batería que la GPU haría casi gratis. El
mantenedor pidió anotar, a futuro, el vídeo por hardware **fijándonos en cómo lo hacen Linux y FreeBSD**.

## Cómo lo hacen Linux y FreeBSD

- **Interfaz común: VA-API** (libva). El programa (FFmpeg con `-hwaccel vaapi`, mpv, el navegador) habla con libva, y libva carga
  el driver de la GPU: **Intel** `iHD` (media-driver, Gen8 en adelante) o `i965` (hasta Gen9); **AMD** el `radeonsi` de Mesa
  (motores **UVD/VCE**, luego **VCN**); **NVIDIA** NVDEC/NVENC (con el driver propietario; en nouveau solo las antiguas con
  firmware extraído). FreeBSD usa lo mismo sobre `drm-kmod` (los drivers DRM de Linux portados).
- **Debajo**, el driver del kernel (i915/xe, amdgpu/radeon) da acceso al **motor de vídeo** de la GPU: en Intel el **VDBOX/VEBOX**
  (MFX en Gen7-Gen11, VDENC/HuC en Gen9+, con firmware **HuC/GuC** desde Gen9 para algunos modos); en AMD el **UVD/VCE/VCN**, con
  **firmware** obligatorio (redistribuible en linux-firmware).
- FFmpeg: cada códec tiene su «hwaccel» que manda al hardware los cortes (slices) ya analizados; el análisis del flujo sigue en la
  CPU.

## Firmware: qué hace falta y si se puede redistribuir

| Fabricante | Firmware de vídeo | ¿Redistribuible? | Licencia (en linux-firmware) |
|---|---|---|---|
| Intel Gen7-Gen9 (decodificar H.264 y MPEG-2 por MFX) | ninguno | — | — |
| Intel Gen9+ (algunos modos y la codificación: HuC/GuC) | `i915/*_huc_*.bin`, `*_guc_*.bin` | sí, en binario y sin modificar | `LICENSE.i915` |
| AMD UVD/VCE/VCN (R6xx en adelante) | `radeon/*_uvd.bin`, `amdgpu/*_vcn.bin`… | sí, en binario y sin modificar | `LICENSE.radeon`, `LICENSE.amdgpu` |
| NVIDIA NVDEC (Maxwell 2+) | firmado por NVIDIA (en las nuevas, vía GSP) | se puede copiar, pero solo carga firmado | `LICENCE.nvidia` |

«Redistribuible» = puede ir en las imágenes de SaguiOS, también en las públicas, copiado tal cual y con su fichero de licencia al
lado (no es software libre: sin fuentes), igual que el firmware de los Wi-Fi Realtek o de las Radeon (D073). Intel y AMD sin
problema; el comienzo propuesto (Intel Gen7-Gen9) no necesita firmware. NVIDIA queda fuera, como su 3D en Maxwell 2+.

## Códecs por generación (lo que el hardware sabe hacer)

D = decodificar, C = codificar. Datos generales de cada familia (Intel media-driver/i965, Mesa radeonsi); **comprobar con sus
tablas antes de implementar** cada uno. En negrita, las máquinas del mantenedor.

| GPU | MPEG-2 | H.264 | VC-1 | JPEG | VP8 | HEVC/H.265 | VP9 | AV1 |
|---|---|---|---|---|---|---|---|---|
| Intel Gen7 Ivy Bridge (**L850, HD 4000**) | D | D, C | D | — | — | — | — | — |
| Intel Gen7.5 Haswell | D, C | D, C | D | D | — | — | — | — |
| Intel Gen8 Broadwell | D, C | D, C | D | D | D | — | — | — |
| Intel Gen9 Skylake | D, C | D, C | D | D, C | D, C | D, C (8 bits) | — | — |
| Intel Gen9.5 Kaby/Coffee/Whiskey Lake (**Dell UHD 620**) | D, C | D, C | D | D, C | D, C | D, C (10 bits) | D (10 bits) | — |
| Intel Gen11 Ice Lake | D, C | D, C | D | D, C | D | D, C | D, C | — |
| Intel Gen12 Tiger/Alder Lake (**U7411, Iris Xe**) | D, C | D, C | D | D, C | — | D, C (12 bits D) | D, C | D (10 bits) |
| AMD UVD2 R7xx/Evergreen (**HD 4500 del dv7**) | D | D | D | — | — | — | — | — |
| AMD UVD3 Northern Islands (**HD 7600M**) | D | D (y MVC) | D | — | — | — | — | — |
| AMD UVD/VCE GCN 1.0-1.2 | D | D, C (VCE) | D | — | — | — | — | — |
| AMD UVD6/VCE3.4 Polaris | D | D, C | D | — | — | D, C | — | — |
| AMD VCN Vega/Raven, RDNA 1-2 | D | D, C | D | D | — | D, C | D | D (RDNA 2) |

Orden de trabajo para SaguiVA (lo que más se usa primero): **1)** H.264 D (todas), **2)** HEVC y VP9 D (Gen9.5+), **3)** H.264 C,
**4)** AV1 D (Gen12, RDNA 2), **5)** el resto. MPEG-2 y VC-1 solo si algún uso real lo pide (el MPEG-1 de la libsagui ya basta para
los vídeos del sistema).

## Propuesta (por fases)

1. **SaguiVA** (nombre elegido por el mantenedor, 2026-11-28): interfaz propia pequeña junto a `gpu3d` (biblioteca `libsaguiva` en el
   userland y su parte en el kernel): «abrir sesión de decodificación (códec, tamaño)», «mandar un
   corte con sus parámetros», «cuadro listo en esta superficie», como VA-API pero mínima; y un **hwaccel `saguiva` de FFmpeg** que la use.
2. **Primera GPU: Intel**, que es la mejor documentada (PRM públicos, y el media-driver de Intel es MIT):
   - **Gen7-Gen9 (Ivy Bridge a Kaby Lake)**: MFX para H.264 y MPEG-2 sin firmware. Máquinas: Toshiba L850 (HD 4000), Dell UHD 620.
   - **Gen12 (Tiger Lake)**: H.264/HEVC/VP9/AV1 por el VDBOX, ya con el 3D de Gen12 funcionando (D500). Máquina: Fujitsu U7411.
3. **AMD**: UVD de las R7xx/Evergreen (HD 4500 del dv7, HD 7600M) con su firmware; VCN más adelante.
4. **Codificación**: después de la decodificación (VDENC en Intel, VCE en AMD).
5. **Uso**: el reproductor de SaguiOS, el `<video>` de Cipó y `ffmpeg -hwaccel`.

## Historias de usuario

- **HU-147.1** Como usuario de un PC antiguo, quiero ver vídeo H.264 a 720p/1080p en tiempo real, para que no vaya a saltos.
- **HU-147.2** Como usuario de portátil, quiero que el vídeo lo decodifique la GPU, para gastar menos batería y CPU.
- **HU-147.3** Como quien convierte vídeo con `ffmpeg`, quiero codificar H.264 por la GPU, para que sea varias veces más rápido.
- **HU-147.4** Como mantenedor, quiero que, si la GPU no puede, se vuelva solo a la CPU con el motivo, como en el 2D y el 3D.

## Criterios de aceptación

- [ ] Un H.264 1080p se decodifica en tiempo real en una máquina donde por CPU no llega (medido con `ffmpeg -benchmark`).
- [ ] Los cuadros salen iguales (o dentro de la tolerancia del códec) que por la CPU.
- [ ] Sin la GPU adecuada o con un fallo, vuelta a la CPU con el motivo en el registro.
- [ ] Decisión registrada en `docs/decisoes.md` y fila en `docs/gpus.md` (columna nueva «Vídeo por GPU»).

## Notas

- Depende de: la mejora de FFmpeg con ensamblador e hilos (más barata, va antes), y del soporte de GPU de cada familia (`docs/gpus.md`).
- Firmware: Intel HuC/GuC y AMD UVD/VCE/VCN están en linux-firmware con licencias redistribuibles; NVIDIA NVDEC necesita su
  firmware firmado: fuera, como el 3D de Maxwell 2+.
- Referencias: VA-API/libva (MIT), Intel media-driver (MIT), Mesa `radeonsi` (MIT), y los drivers DRM de Linux (GPL) para entender.
