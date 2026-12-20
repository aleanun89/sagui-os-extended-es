/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* AL/al.h - la parte de OpenAL 1.1 que usa Luanti (D675), para la mezcla propia de sagui/openal_sagui.cpp sobre el audio de la
 * SDL 2. Solo declaraciones y los valores de la especificación de OpenAL 1.1; nada de otra implementación. */
#ifndef SAGUI_AL_AL_H
#define SAGUI_AL_AL_H
#ifdef __cplusplus
extern "C" {
#endif

#define AL_API
#define AL_APIENTRY
typedef char ALboolean;
typedef char ALchar;
typedef signed char ALbyte;
typedef unsigned char ALubyte;
typedef short ALshort;
typedef unsigned short ALushort;
typedef int ALint;
typedef unsigned int ALuint;
typedef int ALsizei;
typedef int ALenum;
typedef float ALfloat;
typedef double ALdouble;
typedef void ALvoid;

#define AL_NONE                     0
#define AL_FALSE                    0
#define AL_TRUE                     1
#define AL_SOURCE_RELATIVE          0x202
#define AL_PITCH                    0x1003
#define AL_POSITION                 0x1004
#define AL_VELOCITY                 0x1006
#define AL_LOOPING                  0x1007
#define AL_BUFFER                   0x1009
#define AL_GAIN                     0x100A
#define AL_MIN_GAIN                 0x100D
#define AL_MAX_GAIN                 0x100E
#define AL_ORIENTATION              0x100F
#define AL_SOURCE_STATE             0x1010
#define AL_INITIAL                  0x1011
#define AL_PLAYING                  0x1012
#define AL_PAUSED                   0x1013
#define AL_STOPPED                  0x1014
#define AL_BUFFERS_QUEUED           0x1015
#define AL_BUFFERS_PROCESSED        0x1016
#define AL_REFERENCE_DISTANCE       0x1020
#define AL_ROLLOFF_FACTOR           0x1021
#define AL_MAX_DISTANCE             0x1023
#define AL_SEC_OFFSET               0x1024
#define AL_SAMPLE_OFFSET            0x1025
#define AL_BYTE_OFFSET              0x1026
#define AL_SOURCE_TYPE              0x1027
#define AL_STATIC                   0x1028
#define AL_STREAMING                0x1029
#define AL_UNDETERMINED             0x1030
#define AL_FORMAT_MONO8             0x1100
#define AL_FORMAT_MONO16            0x1101
#define AL_FORMAT_STEREO8           0x1102
#define AL_FORMAT_STEREO16          0x1103
#define AL_FREQUENCY                0x2001
#define AL_BITS                     0x2002
#define AL_CHANNELS                 0x2003
#define AL_SIZE                     0x2004
#define AL_NO_ERROR                 0
#define AL_INVALID_NAME             0xA001
#define AL_INVALID_ENUM             0xA002
#define AL_INVALID_VALUE            0xA003
#define AL_INVALID_OPERATION        0xA004
#define AL_OUT_OF_MEMORY            0xA005
#define AL_VENDOR                   0xB001
#define AL_VERSION                  0xB002
#define AL_RENDERER                 0xB003
#define AL_EXTENSIONS               0xB004
#define AL_DOPPLER_FACTOR           0xC000
#define AL_SPEED_OF_SOUND           0xC003
#define AL_DISTANCE_MODEL           0xD000
#define AL_INVERSE_DISTANCE         0xD001
#define AL_INVERSE_DISTANCE_CLAMPED 0xD002

ALenum alGetError(void);
const ALchar *alGetString(ALenum param);
ALboolean alIsExtensionPresent(const ALchar *name);
void alDistanceModel(ALenum model);
void alDopplerFactor(ALfloat v);
void alSpeedOfSound(ALfloat v);

void alListenerf(ALenum param, ALfloat v);
void alListener3f(ALenum param, ALfloat x, ALfloat y, ALfloat z);
void alListenerfv(ALenum param, const ALfloat *v);

void alGenSources(ALsizei n, ALuint *ids);
void alDeleteSources(ALsizei n, const ALuint *ids);
void alSourcef(ALuint id, ALenum param, ALfloat v);
void alSource3f(ALuint id, ALenum param, ALfloat x, ALfloat y, ALfloat z);
void alSourcei(ALuint id, ALenum param, ALint v);
void alGetSourcef(ALuint id, ALenum param, ALfloat *v);
void alGetSourcei(ALuint id, ALenum param, ALint *v);
void alSourcePlay(ALuint id);
void alSourcePause(ALuint id);
void alSourceStop(ALuint id);
void alSourceQueueBuffers(ALuint id, ALsizei n, const ALuint *bufs);
void alSourceUnqueueBuffers(ALuint id, ALsizei n, ALuint *bufs);

void alGenBuffers(ALsizei n, ALuint *ids);
void alDeleteBuffers(ALsizei n, const ALuint *ids);
void alBufferData(ALuint id, ALenum format, const ALvoid *data, ALsizei size, ALsizei freq);

#ifdef __cplusplus
}
#endif
#endif
