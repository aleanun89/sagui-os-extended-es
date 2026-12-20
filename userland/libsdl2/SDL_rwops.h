/* SDL_rwops.h - SDL_RWops mínimo del SaguiOS (D374): leer y escribir ficheros y memoria con la API de la
 * SDL 2 (SDL_RWFromFile, SDL_RWFromMem, SDL_RWread...). Implementación: sdl2_rwops.c. Lo usan las capas
 * SDL2_image y SDL2_mixer (IMG_Load_RW, Mix_LoadWAV_RW...). */
#ifndef SDL_RWOPS_H_SAGUI
#define SDL_RWOPS_H_SAGUI
#include <stddef.h>
#include "SDL.h"
#ifdef __cplusplus
extern "C" {
#endif
#define RW_SEEK_SET 0
#define RW_SEEK_CUR 1
#define RW_SEEK_END 2
typedef struct SDL_RWops {
    Sint64 (*size)(struct SDL_RWops *ctx);
    Sint64 (*seek)(struct SDL_RWops *ctx, Sint64 offset, int whence);
    size_t (*read)(struct SDL_RWops *ctx, void *ptr, size_t size, size_t maxnum);
    size_t (*write)(struct SDL_RWops *ctx, const void *ptr, size_t size, size_t num);
    int (*close)(struct SDL_RWops *ctx);
    Uint32 type;
    /* Como en la SDL 2: los datos de cada tipo van en «hidden»; los de un SDL_RWops del programa
     * (SDL_RWOPS_UNKNOWN, como el de OpenRCT2) en hidden.unknown (D671). */
    union {
        struct { void *data1, *data2, *data3; } unknown;
    } hidden;
} SDL_RWops;
#define SDL_RWOPS_UNKNOWN   0U
#define SDL_RWOPS_WINFILE   1U
#define SDL_RWOPS_STDFILE   2U
#define SDL_RWOPS_JNIFILE   3U
#define SDL_RWOPS_MEMORY    4U
#define SDL_RWOPS_MEMORY_RO 5U
SDL_RWops *SDL_RWFromFile(const char *file, const char *mode);
SDL_RWops *SDL_RWFromMem(void *mem, int size);
SDL_RWops *SDL_RWFromConstMem(const void *mem, int size);
SDL_RWops *SDL_AllocRW(void);
void SDL_FreeRW(SDL_RWops *area);
Sint64 SDL_RWsize(SDL_RWops *ctx);
Sint64 SDL_RWseek(SDL_RWops *ctx, Sint64 offset, int whence);
Sint64 SDL_RWtell(SDL_RWops *ctx);
size_t SDL_RWread(SDL_RWops *ctx, void *ptr, size_t size, size_t maxnum);
size_t SDL_RWwrite(SDL_RWops *ctx, const void *ptr, size_t size, size_t num);
int SDL_RWclose(SDL_RWops *ctx);
/* Leer y escribir enteros con orden de bytes (D671). Si falta, ReadU8/LE/BE dan 0. */
Uint8  SDL_ReadU8(SDL_RWops *src);
Uint16 SDL_ReadLE16(SDL_RWops *src);
Uint16 SDL_ReadBE16(SDL_RWops *src);
Uint32 SDL_ReadLE32(SDL_RWops *src);
Uint32 SDL_ReadBE32(SDL_RWops *src);
Uint64 SDL_ReadLE64(SDL_RWops *src);
Uint64 SDL_ReadBE64(SDL_RWops *src);
size_t SDL_WriteU8(SDL_RWops *dst, Uint8 v);
size_t SDL_WriteLE16(SDL_RWops *dst, Uint16 v);
size_t SDL_WriteBE16(SDL_RWops *dst, Uint16 v);
size_t SDL_WriteLE32(SDL_RWops *dst, Uint32 v);
size_t SDL_WriteBE32(SDL_RWops *dst, Uint32 v);
size_t SDL_WriteLE64(SDL_RWops *dst, Uint64 v);
size_t SDL_WriteBE64(SDL_RWops *dst, Uint64 v);
/* Un BMP sin comprimir de 8, 24 o 32 bits a una superficie (D671). NULL si no se puede. */
struct SDL_Surface;
struct SDL_Surface *SDL_LoadBMP_RW(SDL_RWops *src, int freesrc);
#define SDL_LoadBMP(arquivo) SDL_LoadBMP_RW(SDL_RWFromFile((arquivo), "rb"), 1)
/* Lee el resto del flujo a un búfer de malloc (extensión nuestra); *n = bytes. NULL si falla. */
void *SDL_LoadFile_RW(SDL_RWops *src, size_t *n, int cerrar);
#ifdef __cplusplus
}
#endif
#endif
