// SPDX-License-Identifier: GPL-2.0-or-later
/* trim_fs.c - TRIM del espacio libre de un sistema de archivos montado (D621).
 *
 * El equivalente a «fstrim»: recorre el mapa de bloques libres de un volumen montado con
 * escritura y manda al disco un descarte (AHCI: DATA SET MANAGEMENT; NVMe: Dataset Management)
 * por cada tramo libre contiguo de un tamaño mínimo. Va en el kernel porque solo él sabe qué
 * está libre SIN CARRERAS: el mapa de bloques y el descarte tienen que verse bajo el mismo cerrojo.
 *
 * Seguridad (lo crítico: un bloque asignado entre leer el mapa y descartar perdería datos):
 *   1. trim_fs_montagem toma trava_fs (el cerrojo de TODAS las operaciones de archivos) para
 *      cada trozo; mientras lo tiene nadie asigna ni libera nada de ningún volumen, y el
 *      trozo se mira y se descarta sin soltarlo. Al soltarlo entre trozos, un proceso que
 *      asigne bloques ya no puede afectar a lo que se mira después: cada trozo vuelve a leer el
 *      mapa en el momento de descartar.
 *   2. Antes de mirar el mapa, el trozo vacía la caché del sistema de archivos y la caché de
 *      discos (trim_fs_sincronizar): lo que el mapa en memoria dice «libre» es lo que el disco
 *      ya dice «libre». Así una caída de luz justo después no deja un inodo en disco apuntando
 *      a un bloque descartado.
 *   3. Con el tramo libre hallado, se encoge hacia dentro hasta los bloques de 4 KB de la caché
 *      de discos y se descarta; después se olvidan los bloques de la caché de discos que caen
 *      enteros dentro (nada sucio queda: ya se vació). Lo que el sistema de archivos tiene
 *      SIN grabar no existe en ese instante, porque el trozo corre bajo trava_fs.
 *   4. Solo se descarta lo que el mapa marca libre; los metadatos (superbloque, descriptores,
 *      mapas, tablas de inodos, FAT, sector de arranque) están marcados como usados por el
 *      propio formato, y el sector 0 de un volumen jamás es un bloque libre.
 * Solo con escritura permitida, solo en discos cuyo driver manda TRIM, y solo root (lo exige la
 * tabla de permisos de la llamada: permisos.c). */
#include "montagem.h"
#include "cache_disco.h"
#include "console.h"
#include "cpu.h"
#include "processo.h"
#include "relogio.h"
#include "texto.h"
#include "trim_fs.h"

#define MIN_KB_PADRAO 1024u   /* tramos libres de menos de 1 MB no merecen una orden */

int trim_fs_sincronizar(disco_t *vol)
{
    return disco_sincronizar(vol);   /* la caché de discos (D281) entera de ese disco */
}

int trim_fs_tramo(disco_t *vol, uint32_t lba, uint32_t n, trim_est_t *est)
{
    disco_t *r = disco_raiz(vol);
    if (!r->descartar || r->trim != TRIM_SIM) return ERRO_NAO_SUPORTADO;
    if (lba >= vol->setores || n > vol->setores - lba) return ERRO_INVALIDO;
    uint32_t ini = (vol->pai ? vol->inicio : 0) + lba;
    uint32_t fim = ini + n;
    if (fim < ini) return ERRO_INVALIDO;
    ini = (ini + 7u) & ~7u;     /* hacia dentro, a bloques de 4 KB (8 sectores) del disco entero */
    fim &= ~7u;
    if (fim <= ini || fim - ini < est->min_setores) return 0;
    uint32_t q = fim - ini;
    int x = r->descartar(r, ini, q);
    cache_disco_invalidar(r, ini, q);
    disco_tabela_esquecer(r, ini, q);
    if (x < 0) { if (!est->erro) est->erro = ERRO_ACESSO; return ERRO_ACESSO; }
    est->tramos++;
    est->bytes += (uint64_t)q * 512;
    return 0;
}

/* Un tic de espera (ceder la CPU a otros procesos entre trozos). */
static void ceder_un_tic(void)
{
    static const char canal = 0;
    processo_t *eu = processo_atual();
    if (!eu || eu->pid == 0) return;
    eu->acordar_em = relogio_tiques() + 1;
    bool i0 = int_salva_desliga();
    bloquear(&canal);
    ceder();
    int_restaura(i0);
}

int trim_fs_montagem(const char *ponto, uint32_t min_kb, uint32_t *tramos, uint32_t *kb)
{
    const char *rel = NULL;
    montagem_t *m = montagem_de(ponto, &rel);
    if (!m || !rel || *rel) return ERRO_NAO_EXISTE;
    uint32_t geracao = m->geracao;
    if (!m->fs->trim) return ERRO_NAO_SUPORTADO;
    if (m->opcoes & MONTAR_SO_LEITURA) return ERRO_SO_LEITURA;
    disco_t *r = disco_raiz(m->disco);
    if (!r->descartar || r->trim != TRIM_SIM) return ERRO_NAO_SUPORTADO;

    trim_est_t est;
    memset(&est, 0, sizeof est);
    if (!min_kb) min_kb = MIN_KB_PADRAO;
    est.min_setores = min_kb * 2;
    uint32_t cursor = 0;
    int x = 0;
    for (;;) {
        trava_pegar(&trava_fs);
        /* Con el cerrojo: ¿sigue siendo el mismo montaje, y con escritura? */
        if (!m->usado || m->geracao != geracao || (m->opcoes & MONTAR_SO_LEITURA)) x = ERRO_NAO_EXISTE;
        else x = m->fs->trim(m->priv, &cursor, &est);
        trava_soltar(&trava_fs);
        if (x <= 0) break;
        ceder_un_tic();
    }
    *tramos = est.tramos;
    *kb = (uint32_t)(est.bytes / 1024);
    klog("[TRIM] %s (%s): %u tramos, %u KB descartados%s\n", ponto, m->disco->nome, est.tramos, *kb,
         x < 0 || est.erro ? " (con error)" : "");
    if (x < 0) return x;
    return est.erro ? est.erro : 0;
}
