// SPDX-License-Identifier: GPL-3.0-or-later
/* vorbisfile_sagui.cpp - vorbisfile para Luanti sobre stb_vorbis (D675).
 *
 * Luanti abre los .ogg con ov_fopen (de un fichero) o con ov_open_callbacks (de su memoria), pregunta canales, frecuencia y
 * longitud, y decodifica a 16 bits con signo en little-endian con ov_read, saltando con ov_pcm_seek. stb_vorbis decodifica de
 * memoria, así que se lee el fichero entero al abrir (los sonidos de los juegos son pequeños; la música, unos MB). */
#include "vorbis/vorbisfile.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_HEADER_ONLY
#include "../../stbvorbis/stb_vorbis.c"

static int abrir_memoria(OggVorbis_File *vf, unsigned char *datos, long tam)
{
    int erro = 0;
    stb_vorbis *d = stb_vorbis_open_memory(datos, (int)tam, &erro, nullptr);
    if (!d) {
        free(datos);
        return OV_ENOTVORBIS;
    }
    stb_vorbis_info i = stb_vorbis_get_info(d);
    if (i.channels < 1 || i.channels > 2) {
        stb_vorbis_close(d);
        free(datos);
        return OV_EIMPL;
    }
    memset(vf, 0, sizeof *vf);
    vf->dec = d;
    vf->datos = datos;
    vf->tam = tam;
    vf->total = stb_vorbis_stream_length_in_samples(d);
    vf->vi.version = 0;
    vf->vi.channels = i.channels;
    vf->vi.rate = (long)i.sample_rate;
    return 0;
}

/* Las llamadas de vuelta de Luanti devuelven bytes (no elementos), así que se piden trozos de tamaño 1 elemento. */
int ov_open_callbacks(void *ds, OggVorbis_File *vf, const char *initial, long ibytes, ov_callbacks cb)
{
    long cap = 65536, tam = 0;
    unsigned char *b = (unsigned char *)malloc((size_t)cap);
    if (!b) return OV_EFAULT;
    if (initial && ibytes > 0) {
        while (ibytes > cap) cap *= 2;
        unsigned char *n = (unsigned char *)realloc(b, (size_t)cap);
        if (!n) { free(b); return OV_EFAULT; }
        b = n;
        memcpy(b, initial, (size_t)ibytes);
        tam = ibytes;
    }
    for (;;) {
        if (tam == cap) {
            unsigned char *n = (unsigned char *)realloc(b, (size_t)cap * 2);
            if (!n) { free(b); return OV_EFAULT; }
            b = n;
            cap *= 2;
        }
        size_t r = cb.read_func(b + tam, (size_t)(cap - tam), 1, ds);
        if (r == 0) break;
        tam += (long)r;
    }
    /* vorbisfile se queda la fuente y la cierra en ov_clear; aquí ya no hace falta */
    if (cb.close_func) cb.close_func(ds);
    return abrir_memoria(vf, b, tam);
}

int ov_fopen(const char *path, OggVorbis_File *vf)
{
    FILE *f = fopen(path, "rb");
    if (!f) return OV_EREAD;
    long cap = 65536, tam = 0;
    unsigned char *b = (unsigned char *)malloc((size_t)cap);
    while (b) {
        if (tam == cap) {
            unsigned char *n = (unsigned char *)realloc(b, (size_t)cap * 2);
            if (!n) { free(b); b = nullptr; break; }
            b = n;
            cap *= 2;
        }
        size_t r = fread(b + tam, 1, (size_t)(cap - tam), f);
        if (r == 0) break;
        tam += (long)r;
    }
    fclose(f);
    if (!b) return OV_EFAULT;
    return abrir_memoria(vf, b, tam);
}

int ov_clear(OggVorbis_File *vf)
{
    if (vf->dec) stb_vorbis_close((stb_vorbis *)vf->dec);
    free(vf->datos);
    memset(vf, 0, sizeof *vf);
    return 0;
}

long ov_streams(OggVorbis_File *vf) { return vf->dec ? 1 : 0; }
long ov_seekable(OggVorbis_File *vf) { return vf->dec ? 1 : 0; }
vorbis_info *ov_info(OggVorbis_File *vf, int link) { return vf->dec && link <= 0 ? &vf->vi : nullptr; }
ogg_int64_t ov_pcm_total(OggVorbis_File *vf, int i) { return vf->dec && i <= 0 ? vf->total : OV_EINVAL; }
double ov_time_total(OggVorbis_File *vf, int i)
{
    return vf->dec && i <= 0 && vf->vi.rate > 0 ? (double)vf->total / (double)vf->vi.rate : (double)OV_EINVAL;
}
ogg_int64_t ov_pcm_tell(OggVorbis_File *vf) { return vf->dec ? vf->pos : OV_EINVAL; }

int ov_pcm_seek(OggVorbis_File *vf, ogg_int64_t pos)
{
    if (!vf->dec || pos < 0 || pos > vf->total) return OV_EINVAL;
    if (!stb_vorbis_seek((stb_vorbis *)vf->dec, (unsigned)pos)) return OV_EBADLINK;
    vf->pos = pos;
    return 0;
}

long ov_read(OggVorbis_File *vf, char *buffer, int length, int bigendianp, int word, int sgned, int *bitstream)
{
    if (!vf->dec || bigendianp || word != 2 || !sgned) return OV_EINVAL;
    if (bitstream) *bitstream = 0;
    int ch = vf->vi.channels;
    int n = length / (2 * ch);
    if (n <= 0) return OV_EINVAL;
    int f = stb_vorbis_get_samples_short_interleaved((stb_vorbis *)vf->dec, ch, (short *)buffer, n * ch);
    vf->pos += f;
    return (long)f * 2 * ch;
}
