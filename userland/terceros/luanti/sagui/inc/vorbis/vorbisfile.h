/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* vorbis/vorbisfile.h - la parte de la API de vorbisfile que usa Luanti (D675), hecha sobre stb_vorbis (el decodificador que
 * ya trae SaguiOS, userland/terceros/stbvorbis/) en sagui/vorbisfile_sagui.cpp. Solo declaraciones. */
#ifndef SAGUI_VORBISFILE_H
#define SAGUI_VORBISFILE_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef long long ogg_int64_t;

typedef struct {
    size_t (*read_func)(void *ptr, size_t size, size_t nmemb, void *datasource);
    int (*seek_func)(void *datasource, ogg_int64_t offset, int whence);
    int (*close_func)(void *datasource);
    long (*tell_func)(void *datasource);
} ov_callbacks;

typedef struct {
    int version;
    int channels;
    long rate;
    long bitrate_upper, bitrate_nominal, bitrate_lower, bitrate_window;
    void *codec_setup;
} vorbis_info;

typedef struct {
    void *dec;               /* el stb_vorbis */
    unsigned char *datos;    /* el fichero entero, en memoria */
    long tam;
    ogg_int64_t pos;         /* la muestra siguiente */
    ogg_int64_t total;
    vorbis_info vi;
} OggVorbis_File;

#define OV_FALSE      -1
#define OV_EOF        -2
#define OV_HOLE       -3
#define OV_EREAD      -128
#define OV_EFAULT     -129
#define OV_EIMPL      -130
#define OV_EINVAL     -131
#define OV_ENOTVORBIS -132
#define OV_EBADLINK   -137

int ov_open_callbacks(void *datasource, OggVorbis_File *vf, const char *initial, long ibytes, ov_callbacks callbacks);
int ov_fopen(const char *path, OggVorbis_File *vf);
int ov_clear(OggVorbis_File *vf);
long ov_streams(OggVorbis_File *vf);
long ov_seekable(OggVorbis_File *vf);
vorbis_info *ov_info(OggVorbis_File *vf, int link);
ogg_int64_t ov_pcm_total(OggVorbis_File *vf, int i);
double ov_time_total(OggVorbis_File *vf, int i);
ogg_int64_t ov_pcm_tell(OggVorbis_File *vf);
int ov_pcm_seek(OggVorbis_File *vf, ogg_int64_t pos);
long ov_read(OggVorbis_File *vf, char *buffer, int length, int bigendianp, int word, int sgned, int *bitstream);

#ifdef __cplusplus
}
#endif
#endif
