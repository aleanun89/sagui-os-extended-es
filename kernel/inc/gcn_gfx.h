// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_gfx.h - el anillo GFX de Carrizo (gfx8) en el kernel (D618, v8.5.9r3c). Lo pone en marcha el driver del 2D
 * (acel_gcn_sdma.c) cuando el SDMA ya funciona y «kconfig gfx_gcn=anillo» lo pide; si algo falla, el CP se para, los
 * registros vuelven a como estaban y el 2D sigue igual. Los paquetes y la carga del microcódigo son los de gcn_pm4.c.
 *
 * La zona del GFX (GCN_GFX_BYTES, en la memoria robada, alineada a 64 KB) se reparte así:
 *   0       el anillo (64 KB)
 *   64 KB   la página de control: +0 el puntero de lectura que escribe el CP, +256 lo de WRITE_DATA, +512 la valla
 *   68 KB   D634: los sombreadores del primer triángulo (VS en 68 KB, PS en 69 KB) y su destino de 64x64 en 96 KB
 *           (16 KB; gcn_tri.h); el resto, libre
 *   128 KB  D629: la tabla de la carga por el SMU (4 KB) y desde 132 KB las imágenes del CE, el PFP, el ME y el RLC,
 *           cada una en páginas de 4 KB (unos 64 KB; el SMU las lee de ahí con su dirección del MC). */
#ifndef SAGUI_GCN_GFX_H
#define SAGUI_GCN_GFX_H

#include "tipos.h"
#include "gcn_pm4.h"

#define GCN_GFX_BYTES        (256u * 1024u)
#define GCN_GFX_ANEL_BYTES   (64u * 1024u)
#define GCN_GFX_CTRL         GCN_GFX_ANEL_BYTES
#define GCN_GFX_LIVRE        (GCN_GFX_ANEL_BYTES + 4096u)
#define GCN_GFX_SMU_TOC      (128u * 1024u)
#define GCN_GFX_SMU_UCODE    (132u * 1024u)
/* D629, quinta revisión: lo que hay que mapear del BAR 5 para el GFX. Los registros del GFX llegan hasta
 * RLC_GPM_UCODE_DATA (0xF83D, 0x3E0F4 en bytes): con los 128 KB del 2D, SCRATCH_REG0 (0xC040), el RLC (0xEC00) y los
 * UCODE_DATA (0xF8xx) caían fuera de la ventana, en la siguiente de la franja del kernel (memoria de otro). El BAR 5
 * de CIK/VI es de 256 KB (rmmio_size de amdgpu). */
#define GCN_GFX_MMIO_TAM     (256u * 1024u)

/* D638: la memoria del 3D (gcn_gfx_3d_tomar). */
typedef struct gcn_gfx_mem3d {
    uint64_t mc;                           /* en el MC */
    volatile uint8_t *esc, *lei;           /* ver gcn_gfx_ctx_t.m3d */
    uint32_t bytes, lei_bytes;
    /* La pantalla visible (para presentar sin volver a la RAM, D432): BGRX lineal en el MC. tela_larg 0: no se sabe. */
    uint64_t tela_mc;
    uint32_t tela_passo_px, tela_larg, tela_alt;
    /* D677: la zona grande (solo APU): x_bytes en el MC desde x_mc, que la CPU ve por la RAM física x_fis. Sin ventana fija:
     * el driver la mapea por trozos cuando la necesita (subir texturas, copiar un destino). x_bytes 0: no hay. */
    uint64_t x_mc, x_fis;
    uint32_t x_bytes;
} gcn_gfx_mem3d_t;

typedef struct {
    volatile uint8_t *mmio;                 /* BAR 5 (registros) */
    volatile uint32_t *cpu;                 /* la zona del GFX por el BAR 0, sin caché */
    uint64_t mc;                            /* la zona en el MC (alineada a 64 KB) */
    bool carrizo;                           /* PA_SC_RASTER_CONFIG de Carrizo (2/0) o de Stoney (0/0) */
    void (*hdp_vaciar)(void);               /* lo escrito por el BAR 0 llega a la memoria */
    void (*hdp_invalidar)(void);            /* lo escrito por la GPU se ve por el BAR 0 */
    const uint8_t *(*firmware)(const char *rel, uint32_t *n, char *m, int nm);
    uint64_t (*tsc)(void);
    uint32_t (*us_desde)(uint64_t t0);
    /* D629 (puede ser NULL): se llama una vez con el RLC en marcha, los relojes como Linux y el CP aún sin cargar (para
     * medir el DPM de la SCLK con el RLC encendido, smu_gcn=libre). */
    void (*com_rlc)(void);
    /* D629, tercera prueba (pueden ser NULL; lo son con «kconfig smu_gcn=no» o si el SMU no contestó): por el SMU, como
     * Linux en Carrizo. smu_gfx_manter: que el SMU no apague VDDGFX ni las CU mientras se usa el GFX (smu_gfx_soltar lo
     * devuelve); smu_carregar: la carga del microcódigo con la tabla en toc_mc (gcn_smu8.h, smu8_carregar_ucode);
     * vid_gfx: SMUSVI_GFX_CURRENTVID crudo (solo lee; 0xFFFFFFFF si no se sabe). */
    bool (*smu_gfx_manter)(char *m, int nm);
    void (*smu_gfx_soltar)(void);
    bool (*smu_carregar)(uint64_t toc_mc, uint32_t mascara, char *m, int nm);
    uint32_t (*vid_gfx)(void);
    /* D638 (puede ser NULL: sin memoria para el 3D): la memoria del 3D, detrás de la zona del GFX en la memoria
     * robada; se mapea la primera vez que se pide (las ventanas del kernel no se devuelven). esc: toda, por el BAR 0,
     * para escribir (WC si la PAT lo da; después hdp_vaciar); lei: los primeros lei_bytes por su dirección física de
     * RAM con caché (para leer lo que escribe la GPU: antes, CLFLUSH). false y el motivo si no hay. */
    bool (*m3d)(struct gcn_gfx_mem3d *m, char *motivo, int nm);
} gcn_gfx_ctx_t;

/* Carga el CP, enciende el anillo GFX 0 y lo prueba (registro, WRITE_DATA, valla EOP). true si pasa todo (el CP
 * queda en marcha, esperando órdenes); false y el motivo si no (el CP parado y todo como estaba). */
bool gcn_gfx_iniciar(const gcn_gfx_ctx_t *c, char *motivo, int nm);
/* Para el CP y deja sus registros como estaban (también el RLC, si se encendió). Sin efecto si no está en marcha. */
void gcn_gfx_parar(const char *porque);
/* Registros y cuentas al log [GPU3D] gcn: («acel2d probar --detalle»). */
void gcn_gfx_detalle(const char *fase);
bool gcn_gfx_ativo(void);
/* D640 (de serie): el modo del anillo GFX según «kconfig gfx_gcn»: «automático» (0) es «3d» (4) en Carrizo 1002:9874 (el
 * anillo solo arranca ahí; la escena del arranque decide si el 3D se usa); «no» (1) deja el CP sin tocar. */
static inline uint32_t gcn_gfx_modo(uint32_t kc) { return kc == 0u ? 4u : kc; }
/* D634 («kconfig gfx_gcn=triangulo»): con el anillo en marcha, un triángulo de color constante en un destino de 64x64
 * de la zona, dibujado por la GPU (estado completo, VS y PS propios, DRAW_INDEX_AUTO) y comprobado leyendo la memoria.
 * Cada paso con su valla, su plazo y su línea [GPU3D] gcn: triangulo. true si los píxeles salen donde deben. Si un
 * paso no termina (el CP o la tubería colgados), el anillo se para y todo vuelve a como estaba (el 2D sigue). */
bool gcn_gfx_triangulo(char *motivo, int nm);
/* D637: el «clock gating» del GFX (MGCG, MGLS, CGTS, CGCG y CGLS como Linux) con el anillo en marcha. Tras cambiarlo
 * manda una valla: si no llega, lo deshace (y si ni así, para el anillo). Vuelve solo al parar el anillo. */
bool gcn_gfx_cg(bool ligar, char *motivo, int nm);
bool gcn_gfx_cg_ligado(void);
uint32_t gcn_gfx_cg_estado(void);            /* GCN_CG_* leído ahora (0 con el anillo parado) */
void gcn_gfx_energia_log(const char *que);   /* una línea [GPU3D] gcn: energia con los registros (solo lee) */
/* D637: carga de prueba con el triángulo de la D634 ya dibujado: lo repite durante «ms» (tope 1000). */
bool gcn_gfx_carga(uint32_t ms, uint32_t *desenhos, uint32_t *entregas);
bool gcn_gfx_carga_pronta(void);
/* D637 (acel_gcn_sdma.c): «acel2d gcn …»: 0 estado, 1 una muestra en reposo, 8/9 una pieza de 25 ms con el triángulo en
 * bucle (sin y con el suelo de la SCLK al máximo) y su muestra (el programa duerme entre piezas: aquí dentro no se
 * puede, las llamadas corren con las interrupciones cerradas), 2/3 «clock gating» del GFX
 * encender/apagar, 4/5 UVD y VCE apagar/encender, 6/7 todo el ahorro encender/apagar. Todo al registro [GCN-SMU]/[GPU3D]. */
bool gcn_energia_op(int op);
/* D637: para INFO_GPU_ENERGIA: nivel de la SCLK, la tabla en kHz (0 niveles si no se leyó la VFCT), VDDGFX en mV, la
 * temperatura en miligrados y el modo (GPU_EN_MODO_*). false si el SMU no es nuestro (smu_gcn automático o no). */
bool gcn_energia_resumo(uint32_t *nivel, uint32_t *niveis, uint32_t khz[8], uint32_t *mv, int *temp_mc, uint32_t *modo,
                        char *texto, int nt);
/* D618 (acel_gcn_sdma.c): con smu_gcn=libre, el suelo de la SCLK al máximo mientras haya trabajo 3D y a 0 en reposo. */
void gcn_smu_carga_3d(bool carga);

/* ---- D638: el anillo para el 3D (gpu3d_gcn.c) ---- */
/* Con el anillo en marcha: la memoria del 3D y la tabla de mosaicos lista (GB_TILE_MODE8 lineal; vuelve al parar). La
 * carga de prueba de la D637 deja de valer (el estado del triángulo se pisa). false y el motivo si no se puede. */
bool gcn_gfx_3d_tomar(gcn_gfx_mem3d_t *m, char *motivo, int nm);
/* Añade la valla a «b» (debe quedar sitio: 8 palabras) y lo manda. Devuelve el número de la valla, o 0 si ahora no cabe
 * en el anillo (la GPU aún no ha consumido lo anterior: se puede repetir) o el anillo está parado (gcn_gfx_ativo()). */
uint32_t gcn_gfx_3d_entregar(gcn_pm4_t *b);
#define GCN_GFX_3D_VALLA_DW 8u
#define GCN_GFX_3D_LOTE_MAX 4096u          /* palabras por entrega, con la valla */
/* ¿Ha llegado ya la valla «s»? (las vallas llegan en orden). No espera. */
bool gcn_gfx_3d_valla(uint32_t s);
/* Lo escrito por m3d_esc llega a la memoria (SFENCE y el HDP). */
void gcn_gfx_3d_escrito(void);
/* Una entrega no termina: registros, diagnóstico del CP y anillo parado (todo como estaba; el 2D sigue). */
void gcn_gfx_3d_fallo(const char *que);
/* Contadores de la tubería (como en el triángulo): en «b», PIPELINESTAT_START la primera vez y una muestra (antes o
 * después del dibujo); gcn_gfx_3d_estat_ler da la diferencia de los 11 contadores (GCN_ESTAT_* de gcn_tri.h). */
bool gcn_gfx_3d_estat(gcn_pm4_t *b, bool depois);
void gcn_gfx_3d_estat_ler(uint32_t d[11]);
/* Lo escrito por la GPU se ve por el BAR 0 (antes de leer la pantalla o la memoria del 3D por m3d_esc). */
void gcn_gfx_3d_invalidar(void);
/* Una línea con GRBM_STATUS, CP_STAT, punteros y el fallo de la memoria virtual. */
void gcn_gfx_3d_log(const char *que);

#endif
