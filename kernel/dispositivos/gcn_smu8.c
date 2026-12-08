// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_smu8.c - mensajes al SMU de Carrizo/Stoney para subir la SCLK (D618). Lógica pura (ver gcn_smu8.h);
 * el código es propio, con los números y el orden de amdgpu (Linux 6.6, MIT/X11; docs/terceros.md). */
#include "gcn_smu8.h"

#ifdef R600_ANFITRION
#include <stdio.h>
#define FORMATAR snprintf
#else
#include "console.h"
#define FORMATAR snformatar
#endif

static void dizer(const smu8_io_t *io, const char *l) { if (io->log) io->log(io->ctx, l); }

static const char *nome_msg(uint32_t msg)
{
    switch (msg) {
    case SMU8_MSG_ESTADO:      return "GetFeatureStatus";
    case SMU8_MSG_HABILITAR:   return "EnableAllSmuFeatures";
    case SMU8_MSG_DESABILITAR: return "DisableAllSmuFeatures";
    case SMU8_MSG_SOFT_MIN:    return "SetSclkSoftMin";
    case SMU8_MSG_SOFT_MAX:    return "SetSclkSoftMax";
    case SMU8_MSG_MAX_NIVEL:   return "GetMaxSclkLevel";
    case SMU8_MSG_ATIV_GFX:    return "GetAverageGraphicsActivity";
    case SMU8_MSG_ATIV_GIO:    return "GetAverageGioActivity";
    case SMU8_MSG_DRAM_HI:     return "DriverDramAddrHi";
    case SMU8_MSG_DRAM_LO:     return "DriverDramAddrLo";
    case SMU8_MSG_INIT_JOBS:   return "InitJobs";
    case SMU8_MSG_EXEC_JOB:    return "ExecuteJob";
    case SMU8_MSG_UVD_OFF:     return "UVDPowerOFF";
    case SMU8_MSG_UVD_ON:      return "UVDPowerON";
    case SMU8_MSG_VCE_OFF:     return "VCEPowerOFF";
    case SMU8_MSG_VCE_ON:      return "VCEPowerON";
    default:                   return "?";
    }
}

/* Hasta que RESP_0 no sea 0 o se acabe el plazo; devuelve RESP_0 (0 = sin respuesta). */
static uint32_t esperar_resposta(const smu8_io_t *io, uint32_t ms)
{
    io->prazo(io->ctx, ms);
    for (;;) {
        uint32_t r = io->rd(io->ctx, SMU8_RESP);
        if (r) return r;
        if (io->esgotado(io->ctx)) return io->rd(io->ctx, SMU8_RESP);
    }
}

int smu8_mensagem(const smu8_io_t *io, smu8_estado_t *e, uint32_t msg, uint32_t arg, uint32_t *saida)
{
    char l[160];
    if (e->mudo) return -2;
    /* Solo los doce mensajes de este módulo (nada que toque los voltajes; los dos de la actividad, D629, solo leen; los
     * cuatro de la carga del microcódigo del GFX, D629, solo los manda smu8_carregar_ucode, con gfx_gcn=anillo). */
    if (msg != SMU8_MSG_ESTADO && msg != SMU8_MSG_HABILITAR && msg != SMU8_MSG_DESABILITAR && msg != SMU8_MSG_SOFT_MIN && msg != SMU8_MSG_SOFT_MAX &&
        msg != SMU8_MSG_MAX_NIVEL && msg != SMU8_MSG_ATIV_GFX && msg != SMU8_MSG_ATIV_GIO && msg != SMU8_MSG_DRAM_HI &&
        msg != SMU8_MSG_DRAM_LO && msg != SMU8_MSG_INIT_JOBS && msg != SMU8_MSG_EXEC_JOB &&
        /* D637: los cuatro de UVD y VCE (solo los manda smu8_multimedia_*, con smu_gcn=ahorro o «acel2d gcn»). */
        msg != SMU8_MSG_UVD_OFF && msg != SMU8_MSG_UVD_ON && msg != SMU8_MSG_VCE_OFF && msg != SMU8_MSG_VCE_ON)
        return -1;
    if (!esperar_resposta(io, SMU8_PRAZO_ANTES)) {
        FORMATAR(l, sizeof l, "el SMU no ha terminado el mensaje anterior (MSG %x, RESP 0 tras %u ms): no se manda %s",
                 io->rd(io->ctx, SMU8_MSG), SMU8_PRAZO_ANTES, nome_msg(msg));
        dizer(io, l);
        return -1;
    }
    io->wr(io->ctx, SMU8_ARG, arg);
    io->wr(io->ctx, SMU8_RESP, 0);
    io->wr(io->ctx, SMU8_MSG, msg);
    e->mensagens++;
    uint32_t t0 = io->agora_us ? io->agora_us(io->ctx) : 0;
    uint32_t r = esperar_resposta(io, SMU8_PRAZO_RESPOSTA);
    uint32_t us = io->agora_us ? io->agora_us(io->ctx) - t0 : 0;
    if (!r) {
        e->mudo = true;
        FORMATAR(l, sizeof l, "%s(%x): SIN RESPUESTA en %u ms: no se manda ningun mensaje mas hasta apagar el equipo",
                 nome_msg(msg), arg, SMU8_PRAZO_RESPOSTA);
        dizer(io, l);
        return -2;
    }
    uint32_t s = io->rd(io->ctx, SMU8_ARG);
    if (saida) *saida = s;
    if (e->calado && r == SMU8_OK) return (int)r;
    FORMATAR(l, sizeof l, "%s(%x): respuesta %x%s en %u us, ARG %x", nome_msg(msg), arg, r, r == SMU8_OK ? " (bien)" : " (NO)",
             us, s);
    dizer(io, l);
    return (int)r;
}

uint32_t smu8_ler_ind(const smu8_io_t *io, uint32_t ix)
{
    uint32_t antes = io->rd(io->ctx, SMU8_IND_INDEX);
    io->wr(io->ctx, SMU8_IND_INDEX, ix);
    uint32_t v = io->rd(io->ctx, SMU8_IND_DATA);
    io->wr(io->ctx, SMU8_IND_INDEX, antes);
    return v;
}

void smu8_escrever_ind(const smu8_io_t *io, uint32_t ix, uint32_t v)
{
    uint32_t antes = io->rd(io->ctx, SMU8_IND_INDEX);
    io->wr(io->ctx, SMU8_IND_INDEX, ix);
    io->wr(io->ctx, SMU8_IND_DATA, v);
    io->wr(io->ctx, SMU8_IND_INDEX, antes);
}

/* D625: los votantes de amdgpu (smu8_program_voting_clients) antes de encender o soltar el DPM; se guarda el de la BIOS. */
static void votacao_amdgpu(const smu8_io_t *io, smu8_estado_t *e)
{
    char l[200];
    e->votacao_antes = smu8_ler_ind(io, SMU8_IX_VOTACAO);
    if (e->votacao_antes == SMU8_VOTACAO_AMDGPU || e->votacao_antes == 0xFFFFFFFFu) {
        FORMATAR(l, sizeof l, "CG_FREQ_TRAN_VOTING_0 %x: %s", e->votacao_antes,
                 e->votacao_antes == 0xFFFFFFFFu ? "lee todo unos, no se toca" : "ya es el de amdgpu");
        dizer(io, l);
        return;
    }
    smu8_votacao_log(io, "antes de escribir");
    smu8_escrever_ind(io, SMU8_IX_VOTACAO, SMU8_VOTACAO_AMDGPU);
    e->votacao_tocada = true;
    e->tocado = true;
    uint32_t depois = smu8_ler_ind(io, SMU8_IX_VOTACAO);
    e->votacao_fica = depois == SMU8_VOTACAO_AMDGPU;
    FORMATAR(l, sizeof l, "CG_FREQ_TRAN_VOTING_0 %x -> %x (smu8_program_voting_clients): %s", e->votacao_antes, depois,
             e->votacao_fica ? "se queda" : "NO SE QUEDA (el registro lo gobierna el SMU, o no deja escribir)");
    dizer(io, l);
}

void smu8_votacao_log(const smu8_io_t *io, const char *que)
{
    char l[192];
    uint32_t v[8];
    for (uint32_t i = 0; i < 8; i++) v[i] = smu8_ler_ind(io, SMU8_IX_VOTACAO + 4u * i);
    FORMATAR(l, sizeof l, "CG_FREQ_TRAN_VOTING_0..7 (%s): %x %x %x %x %x %x %x %x", que, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
    dizer(io, l);
}

bool smu8_atividade(const smu8_io_t *io, smu8_estado_t *e, uint32_t *gfx)
{
    bool c = e->calado;
    e->calado = true;
    int r = smu8_mensagem(io, e, SMU8_MSG_ATIV_GFX, 0, gfx);
    e->calado = c;
    return r == SMU8_OK;
}

static uint32_t nivel_atual(const smu8_io_t *io) { return SMU8_NIVEL_ATUAL(smu8_ler_ind(io, SMU8_IX_PERFIL)); }

/* Espera (con plazo) a que el nivel actual sea «alvo»; devuelve los µs o 0 si no llega. */
static uint32_t esperar_nivel(const smu8_io_t *io, uint32_t alvo, uint32_t ms, uint32_t *visto)
{
    uint32_t t0 = io->agora_us ? io->agora_us(io->ctx) : 0;
    io->prazo(io->ctx, ms);
    for (;;) {
        *visto = nivel_atual(io);
        if (*visto == alvo) {
            uint32_t us = io->agora_us ? io->agora_us(io->ctx) - t0 : 0;
            return us ? us : 1;
        }
        if (io->esgotado(io->ctx)) return 0;
    }
}

bool smu8_subir(const smu8_io_t *io, int modo, smu8_estado_t *e, char *m, int nm)
{
    char l[192];
    uint32_t max = 0;
    bool mudo = e->mudo;
    *e = (smu8_estado_t){ 0 };
    e->mudo = mudo;
    if (modo != SMU8_MODO_ALTO && modo != SMU8_MODO_DPM && modo != SMU8_MODO_LIVRE) { FORMATAR(m, (size_t)nm, "modo %d desconocido", modo); return false; }
    if (e->mudo) { FORMATAR(m, (size_t)nm, "el SMU no contesto en este arranque: no se toca"); return false; }
    /* 1. Solo leer: el buzón y el nivel de ahora. */
    e->msg_antes = io->rd(io->ctx, SMU8_MSG);
    e->resp_antes = io->rd(io->ctx, SMU8_RESP);
    if (e->resp_antes == 0xFFFFFFFFu || e->msg_antes == 0xFFFFFFFFu) {
        FORMATAR(m, (size_t)nm, "el buzon del SMU lee todo unos (MSG %x RESP %x): no se toca", e->msg_antes, e->resp_antes);
        return false;
    }
    e->perfil_antes = smu8_ler_ind(io, SMU8_IX_PERFIL);
    e->nivel_antes = SMU8_NIVEL_ATUAL(e->perfil_antes);
    FORMATAR(l, sizeof l, "antes: MSG %x RESP %x, TARGET_AND_CURRENT_PROFILE_INDEX %x (nivel de SCLK %u)", e->msg_antes,
             e->resp_antes, e->perfil_antes, e->nivel_antes);
    dizer(io, l);
    if (e->resp_antes == 0) {
        FORMATAR(m, (size_t)nm, "el SMU no ha contestado al ultimo mensaje de la BIOS (RESP 0): no se toca");
        return false;
    }
    if (e->perfil_antes == 0xFFFFFFFFu || e->nivel_antes >= SMU8_NIVEIS) {
        FORMATAR(m, (size_t)nm, "el nivel actual no vale (%x): no se toca", e->perfil_antes);
        return false;
    }
    /* 2. Cuántos niveles hay (no cambia nada). */
    int r = smu8_mensagem(io, e, SMU8_MSG_MAX_NIVEL, 0, &max);
    if (r != SMU8_OK) {
        FORMATAR(m, (size_t)nm, "GetMaxSclkLevel: %s", r == -1 ? "el SMU estaba ocupado" : r == -2 ? "sin respuesta" : "rechazado");
        return false;
    }
    e->nivel_max = max;
    /* Qué funciones tiene encendidas (solo lee): si el DPM de la SCLK ya lo estaba, «dpm» no lo toca. */
    e->funcoes = 0xFFFFFFFFu;
    if (smu8_mensagem(io, e, SMU8_MSG_ESTADO, 0, &e->funcoes) != SMU8_OK) e->funcoes = 0xFFFFFFFFu;
    if (e->mudo) { FORMATAR(m, (size_t)nm, "GetFeatureStatus: sin respuesta"); return false; }
    e->dpm_antes = e->funcoes != 0xFFFFFFFFu && (e->funcoes & SMU8_PLACAR_SCLK_DPM);
    FORMATAR(l, sizeof l, "funciones del SMU %x: DPM de la SCLK %s", e->funcoes,
             e->funcoes == 0xFFFFFFFFu ? "sin saber" : e->dpm_antes ? "encendido" : "APAGADO");
    dizer(io, l);
    if (max >= SMU8_NIVEIS || max < e->nivel_antes) {
        FORMATAR(m, (size_t)nm, "GetMaxSclkLevel da %u (nivel actual %u): no cuadra, no se toca", max, e->nivel_antes);
        return false;
    }
    if (max == e->nivel_antes && modo == SMU8_MODO_ALTO) {
        e->nivel_depois = max;
        FORMATAR(m, (size_t)nm, "ya esta en el nivel mas alto (%u): nada que hacer", max);
        return true;
    }
    /* 3. (dpm, libre) Los votantes y el DPM de la SCLK encendido, como smu8_enable_dpm_tasks. */
    if (modo == SMU8_MODO_DPM || modo == SMU8_MODO_LIVRE) votacao_amdgpu(io, e);
    if ((modo == SMU8_MODO_DPM || modo == SMU8_MODO_LIVRE) && !e->dpm_antes) {
        r = smu8_mensagem(io, e, SMU8_MSG_HABILITAR, SMU8_SCLK_DPM, NULL);
        e->tocado = true;
        if (r != SMU8_OK) {
            FORMATAR(m, (size_t)nm, "EnableAllSmuFeatures(SCLK_DPM): %s", r == -2 ? "sin respuesta" : "rechazado");
            if (r != -2) (void)smu8_restaurar(io, e, l, sizeof l);
            return false;
        }
        e->dpm_ligado = true;
        /* D629: ¿se encendió de verdad? (el 745 G3 contestó «bien» pero la SCLK no subía con carga). */
        e->funcoes_depois = 0xFFFFFFFFu;
        if (smu8_mensagem(io, e, SMU8_MSG_ESTADO, 0, &e->funcoes_depois) != SMU8_OK) e->funcoes_depois = 0xFFFFFFFFu;
        if (e->mudo) { FORMATAR(m, (size_t)nm, "GetFeatureStatus tras encender: sin respuesta"); return false; }
        e->dpm_confirmado = e->funcoes_depois != 0xFFFFFFFFu && (e->funcoes_depois & SMU8_PLACAR_SCLK_DPM);
        FORMATAR(l, sizeof l, "tras EnableAllSmuFeatures: funciones %x -> %x, DPM de la SCLK %s", e->funcoes, e->funcoes_depois,
                 e->funcoes_depois == 0xFFFFFFFFu ? "sin saber" : e->dpm_confirmado ? "ENCENDIDO" :
                 "SIGUE APAGADO (el SMU acepto el mensaje pero no lo enciende)");
        dizer(io, l);
    } else e->dpm_confirmado = e->dpm_antes;
    if (modo == SMU8_MODO_DPM || modo == SMU8_MODO_LIVRE) {
        /* D629: los votantes otra vez con el DPM ya encendido (el 745 G3 los cambió al encenderlo: 3fffc000). */
        smu8_votacao_log(io, "con el DPM encendido");
        uint32_t v = smu8_ler_ind(io, SMU8_IX_VOTACAO);
        if (v != SMU8_VOTACAO_AMDGPU && v != 0xFFFFFFFFu) {
            smu8_escrever_ind(io, SMU8_IX_VOTACAO, SMU8_VOTACAO_AMDGPU);
            if (!e->votacao_tocada) { e->votacao_antes = v; e->votacao_tocada = true; }
            uint32_t d = smu8_ler_ind(io, SMU8_IX_VOTACAO);
            e->votacao_fica = d == SMU8_VOTACAO_AMDGPU;
            FORMATAR(l, sizeof l, "CG_FREQ_TRAN_VOTING_0 con el DPM encendido %x -> %x: %s", v, d, e->votacao_fica ? "se queda" : "NO SE QUEDA");
            dizer(io, l);
        }
    }
    e->tocado = true;
    if (modo == SMU8_MODO_LIVRE) {
        /* 4. (libre) Todo el margen al SMU, sin forzar nada: SoftMin 0 y SoftMax el más alto. */
        r = smu8_mensagem(io, e, SMU8_MSG_SOFT_MIN, 0, NULL);
        if (r == SMU8_OK) r = smu8_mensagem(io, e, SMU8_MSG_SOFT_MAX, max, NULL);
        if (r != SMU8_OK) {
            FORMATAR(m, (size_t)nm, "SetSclkSoftMin(0)/SoftMax(%u): %s", max, r == -2 ? "sin respuesta" : r == -1 ? "SMU ocupado" : "rechazado");
            if (r != -2) (void)smu8_restaurar(io, e, l, sizeof l);
            return false;
        }
        e->nivel_depois = SMU8_NIVEL_ATUAL(smu8_ler_ind(io, SMU8_IX_PERFIL));
        FORMATAR(l, sizeof l, "DPM de la SCLK encendido y libre entre 0 y %u (ahora %u): el SMU sube y baja solo", max, e->nivel_depois);
        dizer(io, l);
        return true;
    }
    /* 4. smu8_phm_force_dpm_highest: SoftMin y SoftMax al nivel más alto. */
    r = smu8_mensagem(io, e, SMU8_MSG_SOFT_MIN, max, NULL);
    if (r == SMU8_OK) r = smu8_mensagem(io, e, SMU8_MSG_SOFT_MAX, max, NULL);
    if (r != SMU8_OK) {
        FORMATAR(m, (size_t)nm, "SetSclkSoftMin/Max(%u): %s", max, r == -2 ? "sin respuesta" : r == -1 ? "SMU ocupado" : "rechazado");
        if (r != -2) (void)smu8_restaurar(io, e, l, sizeof l);
        return false;
    }
    uint32_t visto = 0;
    e->us_subir = esperar_nivel(io, max, 50, &visto);
    e->nivel_depois = visto;
    FORMATAR(l, sizeof l, "despues: nivel de SCLK %u (pedido %u)%s", visto, max,
             e->us_subir ? "" : ": el nivel no cambio en 50 ms (DPM apagado por la BIOS? probar smu_gcn=dpm)");
    dizer(io, l);
    return true;
}

bool smu8_restaurar(const smu8_io_t *io, smu8_estado_t *e, char *m, int nm)
{
    if (!e->tocado) return true;
    if (e->mudo) { FORMATAR(m, (size_t)nm, "el SMU no contesto: no se puede deshacer (apagar el equipo)"); return false; }
    int r;
    uint32_t visto = 0;
    if (e->dpm_antes) {
        /* La BIOS dejó el DPM de la SCLK encendido: el nivel leído al arrancar era solo un instante. Se le devuelve
         * todo el margen, como smu8_phm_unforce_dpm_levels (mínimo el nivel 0, máximo el más alto), y el SMU elige. */
        r = smu8_mensagem(io, e, SMU8_MSG_SOFT_MIN, 0, NULL);
        if (r == SMU8_OK) r = smu8_mensagem(io, e, SMU8_MSG_SOFT_MAX, e->nivel_max, NULL);
    } else {
        /* DPM apagado o sin saber: bajar al nivel del arranque, primero el máximo y después el mínimo
         * (smu8_phm_force_dpm_lowest), y esperar a que baje antes de apagar el DPM (apagado, se queda donde esté). */
        r = smu8_mensagem(io, e, SMU8_MSG_SOFT_MAX, e->nivel_antes, NULL);
        if (r == SMU8_OK) r = smu8_mensagem(io, e, SMU8_MSG_SOFT_MIN, e->nivel_antes, NULL);
        if (r == SMU8_OK) (void)esperar_nivel(io, e->nivel_antes, 50, &visto);
    }
    if (r == SMU8_OK && e->dpm_ligado) {
        r = smu8_mensagem(io, e, SMU8_MSG_DESABILITAR, SMU8_SCLK_DPM, NULL);
        if (r == SMU8_OK) e->dpm_ligado = false;
    }
    if (r != SMU8_OK) {
        FORMATAR(m, (size_t)nm, "no se pudo volver al nivel %u (respuesta %d)", e->nivel_antes, r);
        return false;
    }
    if (e->votacao_tocada) {   /* D625: el de la BIOS, con el DPM ya como estaba */
        smu8_escrever_ind(io, SMU8_IX_VOTACAO, e->votacao_antes);
        e->votacao_tocada = false;
    }
    e->tocado = false;
    visto = nivel_atual(io);
    char l[128];
    if (e->dpm_antes) FORMATAR(l, sizeof l, "SCLK otra vez libre entre los niveles 0 y %u, como con el DPM de la BIOS (ahora %u)", e->nivel_max, visto);
    else FORMATAR(l, sizeof l, "de vuelta al nivel del arranque %u (ahora %u)", e->nivel_antes, visto);
    dizer(io, l);
    return true;
}

bool smu8_piso(const smu8_io_t *io, smu8_estado_t *e, uint32_t nivel, char *m, int nm)
{
    if (!e->tocado || e->mudo || !(e->dpm_antes || e->dpm_ligado)) {
        FORMATAR(m, (size_t)nm, "la SCLK no esta en nuestras manos con el DPM encendido");
        return false;
    }
    if (nivel > e->nivel_max) { FORMATAR(m, (size_t)nm, "nivel %u por encima del maximo %u", nivel, e->nivel_max); return false; }
    int r = smu8_mensagem(io, e, SMU8_MSG_SOFT_MIN, nivel, NULL);
    if (r != SMU8_OK) {
        FORMATAR(m, (size_t)nm, "SetSclkSoftMin(%u): %s", nivel, r == -2 ? "sin respuesta" : r == -1 ? "SMU ocupado" : "rechazado");
        return false;
    }
    return true;
}

/* ---- D629: el GFX encendido y su microcódigo por el SMU (ver gcn_smu8.h) ---- */

uint32_t smu8_toc_montar(uint32_t *toc, uint32_t max, const smu8_tarefa_t *t, uint32_t n)
{
    if (!n || n > SMU8_TOC_TAREFAS || SMU8_TOC_PALAVRAS(n) > max) return 0;
    for (uint32_t i = 0; i < 8u; i++) toc[i] = 0xFFFFFFFFu;   /* JobList[32] = IGNORE_JOB */
    for (uint32_t i = 0; i < n; i++) {
        uint32_t *w = toc + 8u + 4u * i, prox = i + 1u < n ? i + 1u : 0xFFFFu;   /* END_OF_TASK_LIST */
        /* struct SMU_Task (empaquetada): type, arg (UCODE_ID), next (16 bits); addr.high, addr.low; size_bytes. */
        w[0] = 1u /* TASK_TYPE_UCODE_LOAD */ | (t[i].id & 0xFFu) << 8 | prox << 16;
        w[1] = (uint32_t)(t[i].mc >> 32);
        w[2] = (uint32_t)t[i].mc;
        w[3] = t[i].bytes;
    }
    return SMU8_TOC_PALAVRAS(n);
}

/* Una función del SMU apagada para que no apague el GFX; true si el SMU contestó bien (cambiara o no). */
static bool desligar_funcao(const smu8_io_t *io, smu8_estado_t *e, smu8_gfx_t *g, uint32_t f, const char *nome)
{
    char l[160];
    uint32_t a = 0xFFFFFFFFu, d = 0xFFFFFFFFu;
    if (smu8_mensagem(io, e, SMU8_MSG_ESTADO, 0, &a) != SMU8_OK) return false;
    /* Ni aquí ni en la carga se marca e->tocado: eso es solo de la SCLK (smu8_restaurar); lo del GFX vuelve con
     * smu8_gfx_soltar. */
    if (smu8_mensagem(io, e, SMU8_MSG_DESABILITAR, f, NULL) != SMU8_OK) return false;
    if (smu8_mensagem(io, e, SMU8_MSG_ESTADO, 0, &d) != SMU8_OK) return false;
    if (a != d) g->desligadas |= f;
    if (g->funcoes_antes == 0xFFFFFFFFu) g->funcoes_antes = a;
    g->funcoes_depois = d;
    FORMATAR(l, sizeof l, "%s (DisableAllSmuFeatures(%x)): funciones %x -> %x%s", nome, f, a, d,
             a != d ? ": estaba encendida, vuelve al soltar" : ": sin cambio (ya estaba apagada o no sale en el marcador)");
    dizer(io, l);
    return true;
}

bool smu8_gfx_manter(const smu8_io_t *io, smu8_estado_t *e, smu8_gfx_t *g, char *m, int nm)
{
    char l[160];
    g->funcoes_antes = g->funcoes_depois = 0xFFFFFFFFu;
    g->desligadas = 0;
    g->gfx_mantido = false;
    if (e->mudo) { FORMATAR(m, (size_t)nm, "el SMU no contesto en este arranque"); return false; }
    g->vid_antes = smu8_ler_ind(io, SMU8_IX_VID_GFX);
    bool ok = desligar_funcao(io, e, g, SMU8_VDDGFX, "el SMU ya no apaga VDDGFX") &&
              desligar_funcao(io, e, g, SMU8_GFX_CU_PG, "ni las CU sueltas");
    g->gfx_mantido = g->desligadas != 0;
    g->vid_depois = smu8_ler_ind(io, SMU8_IX_VID_GFX);
    FORMATAR(l, sizeof l, "VDDGFX %u mV -> %u mV (SMUSVI_GFX_CURRENTVID %x -> %x)", SMU8_MV_VID(g->vid_antes),
             SMU8_MV_VID(g->vid_depois), g->vid_antes, g->vid_depois);
    dizer(io, l);
    if (!ok) FORMATAR(m, (size_t)nm, "el SMU no acepto apagar sus funciones del GFX%s", e->mudo ? " (NO CONTESTA)" : "");
    return ok;
}

void smu8_gfx_soltar(const smu8_io_t *io, smu8_estado_t *e, smu8_gfx_t *g)
{
    char l[128];
    if (!g->desligadas || e->mudo) return;
    int r = smu8_mensagem(io, e, SMU8_MSG_HABILITAR, g->desligadas, NULL);
    uint32_t d = 0xFFFFFFFFu;
    if (r == SMU8_OK) (void)smu8_mensagem(io, e, SMU8_MSG_ESTADO, 0, &d);
    FORMATAR(l, sizeof l, "funciones del GFX como estaban (EnableAllSmuFeatures(%x)): %s, funciones %x", g->desligadas,
             r == SMU8_OK ? "bien" : "NO", d);
    dizer(io, l);
    if (r == SMU8_OK) g->desligadas = 0;
    g->gfx_mantido = false;
}

bool smu8_carregar_ucode(const smu8_io_t *io, smu8_estado_t *e, smu8_gfx_t *g, uint64_t toc_mc, uint32_t mascara, char *m, int nm)
{
    char l[192];
    g->carregado = false;
    g->mascara = mascara;
    g->us = 0;
    if (e->mudo) { FORMATAR(m, (size_t)nm, "el SMU no contesto en este arranque"); return false; }
    g->versao = smu8_ler_ind(io, SMU8_IX_FW_VERSAO);
    g->estado_antes = smu8_ler_ind(io, SMU8_IX_UCODE_ESTADO);
    FORMATAR(l, sizeof l, "carga del microcodigo por el SMU (smu8_request_smu_load_fw): firmware del SMU %u.%u.%u, "
             "UcodeLoadStatus %x antes, tabla en el MC %x:%x, se pide %x", (g->versao >> 16) & 0xFFu, (g->versao >> 8) & 0xFFu,
             g->versao & 0xFFu, g->estado_antes, (uint32_t)(toc_mc >> 32), (uint32_t)toc_mc, mascara);
    dizer(io, l);
    if (g->versao == 0xFFFFFFFFu || g->estado_antes == 0xFFFFFFFFu) {
        FORMATAR(m, (size_t)nm, "la cabecera del firmware del SMU lee todo unos: no se toca");
        return false;
    }
    smu8_escrever_ind(io, SMU8_IX_UCODE_ESTADO, 0);
    static const uint32_t ms[4] = { SMU8_MSG_DRAM_HI, SMU8_MSG_DRAM_LO, SMU8_MSG_INIT_JOBS, SMU8_MSG_EXEC_JOB };
    const uint32_t args[4] = { (uint32_t)(toc_mc >> 32), (uint32_t)toc_mc, 0u, 0u };
    for (int i = 0; i < 4; i++) {
        int r = smu8_mensagem(io, e, ms[i], args[i], NULL);
        if (r != SMU8_OK) {
            FORMATAR(m, (size_t)nm, "%s: %s", nome_msg(ms[i]), r == -2 ? "SIN RESPUESTA" : r == -1 ? "SMU ocupado" : "rechazado");
            g->estado_depois = smu8_ler_ind(io, SMU8_IX_UCODE_ESTADO);
            return false;
        }
    }
    /* smu8_check_fw_load_finish: hasta que estén todos los bits pedidos, con plazo. */
    uint32_t t0 = io->agora_us ? io->agora_us(io->ctx) : 0;
    io->prazo(io->ctx, SMU8_PRAZO_CARGA_MS);
    for (;;) {
        g->estado_depois = smu8_ler_ind(io, SMU8_IX_UCODE_ESTADO);
        if ((g->estado_depois & mascara) == mascara) {
            g->us = io->agora_us ? io->agora_us(io->ctx) - t0 : 0;
            if (!g->us) g->us = 1;
            g->carregado = true;
            break;
        }
        if (io->esgotado(io->ctx)) break;
    }
    FORMATAR(l, sizeof l, "UcodeLoadStatus %x tras ExecuteJob(0): %s%s", g->estado_depois,
             g->carregado ? "todo cargado" : "FALTA", g->carregado ? "" : " (no llego en 100 ms)");
    dizer(io, l);
    if (!g->carregado) FORMATAR(m, (size_t)nm, "el SMU no cargo todo en %u ms (UcodeLoadStatus %x, pedido %x)", SMU8_PRAZO_CARGA_MS,
                                g->estado_depois, mascara);
    return g->carregado;
}

/* ---- D637: UVD y VCE apagados, la temperatura y la tabla de la SCLK (ver gcn_smu8.h) ---- */

/* Apaga el DPM de un bloque (anotando si el marcador cambió) y después el bloque. */
static bool mm_desligar_um(const smu8_io_t *io, smu8_estado_t *e, smu8_mm_t *mm, uint32_t dpm, uint32_t msg, const char *nome)
{
    char l[160];
    uint32_t a = 0xFFFFFFFFu, d = 0xFFFFFFFFu;
    if (smu8_mensagem(io, e, SMU8_MSG_ESTADO, 0, &a) != SMU8_OK) return false;
    if (smu8_mensagem(io, e, SMU8_MSG_DESABILITAR, dpm, NULL) != SMU8_OK) return false;
    if (smu8_mensagem(io, e, SMU8_MSG_ESTADO, 0, &d) != SMU8_OK) return false;
    if (a != d) mm->dpm_desligado |= dpm;
    if (mm->funcoes_antes == 0xFFFFFFFFu) mm->funcoes_antes = a;
    mm->funcoes_depois = d;
    int r = smu8_mensagem(io, e, msg, 0, NULL);
    FORMATAR(l, sizeof l, "%s: su DPM fuera (funciones %x -> %x%s) y %s", nome, a, d, a != d ? ", vuelve al encender" : ", sin cambio",
             r == SMU8_OK ? "APAGADO por el SMU" : "el SMU NO lo apaga");
    dizer(io, l);
    return r == SMU8_OK;
}

bool smu8_multimedia_desligar(const smu8_io_t *io, smu8_estado_t *e, smu8_mm_t *mm, char *m, int nm)
{
    if (mm->uvd_off && mm->vce_off) return true;
    if (e->mudo) { FORMATAR(m, (size_t)nm, "el SMU no contesto en este arranque"); return false; }
    uint32_t rv = smu8_ler_ind(io, SMU8_IX_REV);
    mm->rev = SMU8_REV(rv);
    if (rv == 0xFFFFFFFFu || mm->rev == 0) {
        FORMATAR(m, (size_t)nm, "revision del chip %u (ATI_REV_ID_FUSE_MACRO %x): Linux no apaga UVD/VCE en la revision 0", mm->rev, rv);
        return false;
    }
    if (!mm->uvd_off && !mm->vce_off) {
        mm->funcoes_antes = mm->funcoes_depois = 0xFFFFFFFFu;
        mm->dpm_desligado = 0;
        mm->perfil2 = smu8_ler_ind(io, SMU8_IX_PERFIL2);
        mm->ja_desligados = mm->perfil2 == 0;
        if (mm->ja_desligados) {
            char l[160];
            FORMATAR(l, sizeof l, "UVD y VCE ya estan apagados (PROFILE_INDEX_2 0, como los deja la BIOS): no se manda nada y al soltar no se encienden");
            dizer(io, l);
            return true;
        }
    }
    if (!mm->uvd_off) mm->uvd_off = mm_desligar_um(io, e, mm, SMU8_UVD_DPM, SMU8_MSG_UVD_OFF, "UVD (decodificador de video)");
    if (mm->uvd_off && !mm->vce_off) mm->vce_off = mm_desligar_um(io, e, mm, SMU8_VCE_DPM, SMU8_MSG_VCE_OFF, "VCE (codificador de video)");
    if (!mm->uvd_off || !mm->vce_off)
        FORMATAR(m, (size_t)nm, "el SMU no apago %s%s", !mm->uvd_off ? "UVD" : "VCE", e->mudo ? " (NO CONTESTA)" : "");
    return mm->uvd_off && mm->vce_off;
}

bool smu8_multimedia_ligar(const smu8_io_t *io, smu8_estado_t *e, smu8_mm_t *mm, char *m, int nm)
{
    char l[160];
    bool ok = true;
    if (!mm->uvd_off && !mm->vce_off && !mm->dpm_desligado) return true;
    if (e->mudo) { FORMATAR(m, (size_t)nm, "el SMU no contesta: UVD/VCE se quedan apagados hasta apagar el equipo"); return false; }
    if (mm->vce_off) { if (smu8_mensagem(io, e, SMU8_MSG_VCE_ON, 0, NULL) == SMU8_OK) mm->vce_off = false; else ok = false; }
    if (mm->uvd_off) { if (smu8_mensagem(io, e, SMU8_MSG_UVD_ON, 0, NULL) == SMU8_OK) mm->uvd_off = false; else ok = false; }
    if (ok && mm->dpm_desligado) {
        if (smu8_mensagem(io, e, SMU8_MSG_HABILITAR, mm->dpm_desligado, NULL) == SMU8_OK) mm->dpm_desligado = 0; else ok = false;
    }
    uint32_t d = 0xFFFFFFFFu;
    if (ok) (void)smu8_mensagem(io, e, SMU8_MSG_ESTADO, 0, &d);
    FORMATAR(l, sizeof l, "UVD y VCE encendidos otra vez: %s (funciones %x; al empezar %x)", ok ? "bien" : "NO", d, mm->funcoes_antes);
    dizer(io, l);
    if (!ok) FORMATAR(m, (size_t)nm, "el SMU no encendio UVD/VCE%s", e->mudo ? " (NO CONTESTA)" : "");
    return ok;
}

int smu8_temperatura_mc(const smu8_io_t *io)
{
    uint32_t v = smu8_ler_ind(io, SMU8_IX_TEMP);
    if (v == 0xFFFFFFFFu) return -300000;
    int oitavos = (int)(v >> 21);   /* 1/8 °C */
    int mc = oitavos * 125;
    if (v & (1u << 19)) mc -= 49000;
    return mc;
}

static uint32_t rom8(const uint8_t *b, uint32_t tam, uint32_t o) { return o < tam ? b[o] : 0u; }
static uint32_t rom16(const uint8_t *b, uint32_t tam, uint32_t o) { return rom8(b, tam, o) | rom8(b, tam, o + 1u) << 8; }

uint32_t smu8_tabela_sclk(const uint8_t *rom, uint32_t tam, uint32_t khz[SMU8_NIVEIS], uint8_t vid[SMU8_NIVEIS])
{
    if (!rom || tam < 0x200u || rom16(rom, tam, 0) != 0xAA55u) return 0;
    uint32_t rc = rom16(rom, tam, 0x48);                    /* la cabecera ATOM */
    if (!rc || rc + 0x24u > tam || rom8(rom, tam, rc + 4) != 'A' || rom8(rom, tam, rc + 5) != 'T' || rom8(rom, tam, rc + 6) != 'O' ||
        rom8(rom, tam, rc + 7) != 'M')
        return 0;
    uint32_t d = rom16(rom, tam, rc + 0x20);                /* la tabla maestra de datos */
    if (!d || d + 4u + 16u * 2u > tam || rom16(rom, tam, d) < 4u + 16u * 2u) return 0;
    uint32_t pp = rom16(rom, tam, d + 4u + 15u * 2u);       /* PowerPlayInfo */
    if (!pp || pp + 56u > tam) return 0;
    uint32_t pp_tam = rom16(rom, tam, pp);
    if (pp_tam < 56u || pp + pp_tam > tam || rom16(rom, tam, pp + 19u) < 56u) return 0;   /* usTableSize: hasta la TABLE4 */
    uint32_t o = rom16(rom, tam, pp + 54u);                 /* usVddcDependencyOnSCLKOffset */
    if (!o || o + 1u > pp_tam) return 0;
    uint32_t n = rom8(rom, tam, pp + o);
    if (!n || n > SMU8_NIVEIS || o + 1u + 5u * n > pp_tam) return 0;
    uint32_t antes = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t e = pp + o + 1u + 5u * i;
        uint32_t c = rom16(rom, tam, e) | rom8(rom, tam, e + 2u) << 16;   /* en 10 kHz */
        if (c < 1000u || c > 200000u || c < antes) return 0;             /* 10 MHz a 2 GHz, y creciente */
        antes = c;
        khz[i] = c * 10u;
        if (vid) vid[i] = (uint8_t)rom16(rom, tam, e + 3u);
    }
    return n;
}
