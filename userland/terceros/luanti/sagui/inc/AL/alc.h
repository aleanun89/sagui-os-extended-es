/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* AL/alc.h - el dispositivo y el contexto de OpenAL 1.1 que usa Luanti (D675); ver AL/al.h. */
#ifndef SAGUI_AL_ALC_H
#define SAGUI_AL_ALC_H
#ifdef __cplusplus
extern "C" {
#endif

typedef struct ALCdevice ALCdevice;
typedef struct ALCcontext ALCcontext;
typedef char ALCboolean;
typedef char ALCchar;
typedef int ALCint;
typedef int ALCenum;

#define ALC_FALSE             0
#define ALC_TRUE              1
#define ALC_DEVICE_SPECIFIER  0x1005

ALCdevice *alcOpenDevice(const ALCchar *name);
ALCboolean alcCloseDevice(ALCdevice *dev);
ALCcontext *alcCreateContext(ALCdevice *dev, const ALCint *attrs);
void alcDestroyContext(ALCcontext *ctx);
ALCboolean alcMakeContextCurrent(ALCcontext *ctx);
const ALCchar *alcGetString(ALCdevice *dev, ALCenum param);

#ifdef __cplusplus
}
#endif
#endif
