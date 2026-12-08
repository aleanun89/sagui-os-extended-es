// SPDX-License-Identifier: GPL-3.0-only
/* saguios_janela.c - ventana, entrada, portapapeles y sonido de SaguiOS para raylib (D639). Ver saguios_janela.h. */
#include "sagui.h"
#include "gui.h"
#include "saguios_janela.h"

void *sgr_abrir(const char *titulo, int largura, int altura, int redimensionavel)
{
    /* El kernel rechaza títulos de 48 bytes o más (criar_janela_comum): se recorta, como hacen los gestores de ventanas. */
    char t[48];
    unsigned n = 0;
    if (titulo)
        for (; titulo[n] && n < sizeof t - 1; n++)
            t[n] = titulo[n];
    t[n] = 0;
    jan_t *j = jan_abrir(t[0] ? t : "raylib", largura, altura);
    if (!j)
        return 0;
    /* Con JAN_TELA_CHEIA_OK F11 y el botón de maximizar funcionan aunque el tamaño sea fijo (el kernel amplía). */
    jan_estilo(j, (redimensionavel ? JAN_REDIMENSIONAVEL : 0) | JAN_TELA_CHEIA_OK | JAN_ESC_LIVRE, 0, 0);
    return j;
}

void sgr_fechar(void *j) { jan_fechar(j); }
void sgr_mostrar(void *j) { jan_mostrar(j); }
void sgr_tamanho(void *vj, int *l, int *a) { jan_t *j = vj; *l = j->larg; *a = j->alt; }
int sgr_teclas(unsigned char mapa[32]) { return teclas_seguradas(mapa); }
unsigned sgr_ms(void) { return tempo_ms(); }
void sgr_dormir(unsigned ms) { dormir(ms); }
void sgr_cursor_visivel(void *j, int v) { jan_cursor_visivel(j, v != 0); }

int sgr_tela_cheia(void *vj, int ligar)
{
    jan_t *j = vj;
    if (!jan_tela_cheia(j, ligar != 0))
        return 0;
    unsigned t0 = tempo_ms();
    while (tempo_ms() - t0 < 1500) {
        evento_t e;
        if (esperar_evento(j->id, &e, 50) && e.tipo == EV_REDIMENSIONAR && jan_redimensionar(j, &e))
            return 1;
    }
    return 0;
}

void sgr_captura(void *vj, int ligar)
{
    jan_t *j = vj;
    estilo_janela(j->id, JAN_SO_CAPTURA | (ligar ? JAN_CAPTURA : 0), 0, 0);
}

int sgr_evento(void *vj, sgr_ev_t *s)
{
    jan_t *j = vj;
    evento_t e;
    while (proximo_evento(j->id, &e, false)) {
        s->x = e.x; s->y = e.y; s->botao = 0; s->tecla = 0;
        switch (e.tipo) {
        case EV_MOVER: s->tipo = SGR_MOVER; return 1;
        case EV_MOVER_CRU: s->tipo = SGR_MOVER_CRU; return 1;
        case EV_CLIQUE: case EV_SOLTOU:
            s->tipo = e.tipo == EV_CLIQUE ? SGR_BOTAO_ABAIXO : SGR_BOTAO_ACIMA;
            s->botao = (e.botoes & 1) ? 0 : (e.botoes & 4) ? 2 : 1;
            return 1;
        case EV_TECLA:
            s->tipo = SGR_CARACTER; s->tecla = e.tecla;
            return 1;
        case EV_FECHAR: s->tipo = SGR_FECHAR; return 1;
        case EV_REDIMENSIONAR:
            if (jan_redimensionar(j, &e)) { s->tipo = SGR_TAMANHO; s->x = j->larg; s->y = j->alt; return 1; }
            break;
        case EV_RODA: s->tipo = SGR_RODA; s->y = -(int)e.cliques; return 1;
        case EV_RODA_H: s->tipo = SGR_RODA_H; s->x = (int)e.cliques; return 1;
        case EV_CAPTURA_SOLTA: s->tipo = SGR_CAPTURA_SOLTA; return 1;
        default: break;
        }
    }
    return 0;
}

void sgr_copiar_texto(const char *t)
{
    unsigned n = 0;
    while (t[n]) n++;
    copiar_texto(t, n);
}

const char *sgr_colar_texto(void)
{
    static char buf[4096];
    buf[0] = 0;
    colar_texto(buf, sizeof buf);
    return buf;
}

/* Audio: float a 16 bits con recorte, por bloques; audio_escrever bloquea hasta que cabe (da el ritmo). */
static int audio_fd = -2;          /* -2 = sin abrir, < 0 tras un fallo = sin tarjeta */

void sgr_audio_saida(int f32, unsigned canais, unsigned taxa, const void *dados, unsigned frames)
{
    if (audio_fd == -2)
        audio_fd = audio_abrir((int)taxa, (int)canais, 16);
    if (audio_fd < 0)
        return;
    int16_t bloco[1024];
    unsigned total = frames * canais, pos = 0;
    while (pos < total) {
        unsigned n = total - pos > 1024 ? 1024 : total - pos;
        if (f32) {
            const float *f = (const float *)dados + pos;
            for (unsigned i = 0; i < n; i++) {
                float v = f[i] * 32767.0f;
                bloco[i] = v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int16_t)v;
            }
        } else {
            const int16_t *q = (const int16_t *)dados + pos;
            for (unsigned i = 0; i < n; i++)
                bloco[i] = q[i];
        }
        audio_escrever(audio_fd, bloco, n * 2);
        pos += n;
    }
}

void sgr_audio_fim(void)
{
    if (audio_fd >= 0)
        audio_fechar(audio_fd, 1);
    audio_fd = -2;
}
