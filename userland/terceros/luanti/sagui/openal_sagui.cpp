// SPDX-License-Identifier: GPL-3.0-or-later
/* openal_sagui.cpp - un OpenAL 1.1 mínimo para Luanti sobre el audio de la SDL 2 de SaguiOS (D675).
 *
 * Lo que usa Luanti y nada más: búferes de 16 bits (mono o estéreo, a su frecuencia), fuentes con cola de búferes (la música
 * se va encolando a trozos), bucle, volumen, tono, posición en 3D relativa o no al oyente, y el modelo de distancia inverso
 * con tope (AL_INVERSE_DISTANCE_CLAMPED). Sin Doppler (Luanti lo apaga), sin velocidad, sin conos ni efectos.
 *
 * La mezcla va en la llamada de vuelta de la SDL (su hilo de audio): a 44100 Hz, estéreo y 16 bits. Cada fuente que suena se
 * remuestrea con interpolación lineal (frecuencia del búfer x tono / 44100); las mono se reparten entre los dos canales según
 * el ángulo con el oyente (ley de potencia constante) y se atenúan con la distancia, como OpenAL; las estéreo van tal cual
 * (OpenAL no las sitúa en el espacio). Un único cerrojo protege todo: lo toma cada función y la mezcla. */
#include "AL/al.h"
#include "AL/alc.h"
#include <SDL.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>

namespace {

constexpr int FREQ_SAIDA = 44100;

struct Buffer {
    std::vector<short> dados;   // intercalado
    int canais = 1, freq = FREQ_SAIDA;
    unsigned quadros = 0;
};

struct Fonte {
    std::vector<ALuint> fila;   // los búferes en cola (AL_BUFFER deja uno)
    size_t atual = 0;           // el que suena; los de antes ya están procesados
    double pos = 0;             // cuadro dentro del actual (con fracción, por el tono)
    ALint estado = AL_INITIAL;
    bool laco = false, relativa = false;
    float ganho = 1, tom = 1, ref = 1, rolloff = 1, dist_max = 3.4e38f;
    float p[3] = {0, 0, 0};
};

struct Estado {
    std::mutex m;
    std::map<ALuint, Buffer> buffers;
    std::map<ALuint, Fonte> fontes;
    ALuint prox_buffer = 1, prox_fonte = 1;
    ALenum erro = AL_NO_ERROR;
    float ouv_p[3] = {0, 0, 0}, ouv_frente[3] = {0, 0, -1}, ouv_cima[3] = {0, 1, 0}, ouv_ganho = 1;
    SDL_AudioDeviceID disp = 0;
};

Estado &E()
{
    static Estado e;
    return e;
}

void erro(ALenum e)
{
    if (E().erro == AL_NO_ERROR) E().erro = e;
}

Fonte *fonte(ALuint id)
{
    auto it = E().fontes.find(id);
    if (it == E().fontes.end()) { erro(AL_INVALID_NAME); return nullptr; }
    return &it->second;
}

/* Ganancias izquierda y derecha de una fuente mono (el volumen de la fuente y del oyente aparte). */
void espacial(const Estado &e, const Fonte &f, float &esq, float &dir)
{
    float d[3];
    for (int i = 0; i < 3; i++) d[i] = f.relativa ? f.p[i] : f.p[i] - e.ouv_p[i];
    float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    // modelo inverso con tope: la distancia se queda entre la de referencia y la máxima
    float dc = dist < f.ref ? f.ref : (dist > f.dist_max ? f.dist_max : dist);
    float at = f.ref + f.rolloff * (dc - f.ref) > 0 ? f.ref / (f.ref + f.rolloff * (dc - f.ref)) : 1.0f;
    // la derecha del oyente: frente x arriba (OpenAL es de mano derecha; Luanti cambia el signo de la X antes de llamar)
    const float *a = e.ouv_frente, *u = e.ouv_cima;
    float r[3] = {a[1] * u[2] - a[2] * u[1], a[2] * u[0] - a[0] * u[2], a[0] * u[1] - a[1] * u[0]};
    float rn = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    float pan = 0;
    if (dist > 1e-4f && rn > 1e-6f) pan = (d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) / (dist * rn);
    if (pan < -1) pan = -1;
    if (pan > 1) pan = 1;
    esq = at * std::sqrt((1 - pan) * 0.5f);
    dir = at * std::sqrt((1 + pan) * 0.5f);
}

/* Mezcla una fuente en «mix» (n cuadros estéreo en float). */
void misturar(Estado &e, Fonte &f, float *mix, int n)
{
    float ge = 1, gd = 1;
    bool mono_espacial = false;
    while (n > 0 && f.estado == AL_PLAYING) {
        if (f.atual >= f.fila.size()) {
            if (f.laco && !f.fila.empty()) { f.atual = 0; f.pos = 0; continue; }
            f.estado = AL_STOPPED;
            break;
        }
        auto it = e.buffers.find(f.fila[f.atual]);
        if (it == e.buffers.end() || it->second.quadros == 0) { f.atual++; f.pos = 0; continue; }
        const Buffer &b = it->second;
        if (b.canais == 1 && !mono_espacial) {
            espacial(e, f, ge, gd);
            mono_espacial = true;
        }
        float g = f.ganho * e.ouv_ganho;
        double passo = (double)b.freq * f.tom / FREQ_SAIDA;
        if (passo <= 0) passo = 1;
        const short *s = b.dados.data();
        while (n > 0 && f.pos < b.quadros) {
            unsigned i = (unsigned)f.pos;
            float fr = (float)(f.pos - i);
            unsigned j = i + 1 < b.quadros ? i + 1 : i;
            if (b.canais == 1) {
                float v = (s[i] + (s[j] - s[i]) * fr) * g;
                mix[0] += v * ge;
                mix[1] += v * gd;
            } else {
                mix[0] += (s[2 * i] + (s[2 * j] - s[2 * i]) * fr) * g;
                mix[1] += (s[2 * i + 1] + (s[2 * j + 1] - s[2 * i + 1]) * fr) * g;
            }
            mix += 2;
            n--;
            f.pos += passo;
        }
        if (f.pos >= b.quadros) {
            f.pos -= b.quadros;
            f.atual++;
            if (f.atual >= f.fila.size() && f.laco) f.atual = 0;
        }
    }
}

void chamada(void *, Uint8 *saida, int bytes)
{
    Estado &e = E();
    int n = bytes / 4;
    static std::vector<float> mix;
    mix.assign((size_t)n * 2, 0.0f);
    {
        std::lock_guard<std::mutex> l(e.m);
        for (auto &fp : e.fontes)
            if (fp.second.estado == AL_PLAYING) misturar(e, fp.second, mix.data(), n);
    }
    short *o = (short *)saida;
    for (int i = 0; i < n * 2; i++) {
        float v = mix[(size_t)i];
        o[i] = (short)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
    }
}

} // namespace

struct ALCdevice {};
struct ALCcontext {};
static ALCdevice g_disp;
static ALCcontext g_ctx;

extern "C" {

ALCdevice *alcOpenDevice(const ALCchar *)
{
    Estado &e = E();
    if (e.disp) return &g_disp;
    SDL_InitSubSystem(SDL_INIT_AUDIO);
    SDL_AudioSpec quer, tem;
    memset(&quer, 0, sizeof quer);
    quer.freq = FREQ_SAIDA;
    quer.format = AUDIO_S16SYS;
    quer.channels = 2;
    quer.samples = 1024;
    quer.callback = chamada;
    e.disp = SDL_OpenAudioDevice(nullptr, 0, &quer, &tem, 0);
    if (!e.disp) return nullptr;
    SDL_PauseAudioDevice(e.disp, 0);
    return &g_disp;
}

ALCboolean alcCloseDevice(ALCdevice *)
{
    Estado &e = E();
    if (e.disp) SDL_CloseAudioDevice(e.disp);
    e.disp = 0;
    return ALC_TRUE;
}

ALCcontext *alcCreateContext(ALCdevice *d, const ALCint *) { return d ? &g_ctx : nullptr; }
void alcDestroyContext(ALCcontext *) {}
ALCboolean alcMakeContextCurrent(ALCcontext *) { return ALC_TRUE; }
const ALCchar *alcGetString(ALCdevice *, ALCenum p) { return p == ALC_DEVICE_SPECIFIER ? "SaguiOS (SDL 2)" : ""; }

ALenum alGetError(void)
{
    std::lock_guard<std::mutex> l(E().m);
    ALenum r = E().erro;
    E().erro = AL_NO_ERROR;
    return r;
}

const ALchar *alGetString(ALenum p)
{
    switch (p) {
    case AL_VERSION: return "1.1 (SaguiOS, minimo)";
    case AL_VENDOR: return "SaguiOS";
    case AL_RENDERER: return "mezcla propia sobre la SDL 2";
    case AL_EXTENSIONS: return "";
    default: return nullptr;
    }
}

ALboolean alIsExtensionPresent(const ALchar *) { return AL_FALSE; }
void alDistanceModel(ALenum m)
{
    std::lock_guard<std::mutex> l(E().m);
    if (m != AL_INVERSE_DISTANCE_CLAMPED) erro(AL_INVALID_VALUE);   // es el único que hay (el que pone Luanti)
}
void alDopplerFactor(ALfloat) {}
void alSpeedOfSound(ALfloat) {}

void alListenerf(ALenum p, ALfloat v)
{
    std::lock_guard<std::mutex> l(E().m);
    if (p == AL_GAIN && v >= 0) E().ouv_ganho = v;
    else erro(AL_INVALID_ENUM);
}

void alListener3f(ALenum p, ALfloat x, ALfloat y, ALfloat z)
{
    std::lock_guard<std::mutex> l(E().m);
    if (p == AL_POSITION) { E().ouv_p[0] = x; E().ouv_p[1] = y; E().ouv_p[2] = z; }
    else if (p != AL_VELOCITY) erro(AL_INVALID_ENUM);
}

void alListenerfv(ALenum p, const ALfloat *v)
{
    std::lock_guard<std::mutex> l(E().m);
    if (p == AL_ORIENTATION) {
        memcpy(E().ouv_frente, v, 3 * sizeof(float));
        memcpy(E().ouv_cima, v + 3, 3 * sizeof(float));
    } else if (p == AL_POSITION) memcpy(E().ouv_p, v, 3 * sizeof(float));
    else if (p != AL_VELOCITY) erro(AL_INVALID_ENUM);
}

void alGenSources(ALsizei n, ALuint *ids)
{
    std::lock_guard<std::mutex> l(E().m);
    for (ALsizei i = 0; i < n; i++) {
        ids[i] = E().prox_fonte++;
        E().fontes[ids[i]] = Fonte();
    }
}

void alDeleteSources(ALsizei n, const ALuint *ids)
{
    std::lock_guard<std::mutex> l(E().m);
    for (ALsizei i = 0; i < n; i++) E().fontes.erase(ids[i]);
}

void alSourcef(ALuint id, ALenum p, ALfloat v)
{
    std::lock_guard<std::mutex> l(E().m);
    Fonte *f = fonte(id);
    if (!f) return;
    switch (p) {
    case AL_GAIN: if (v >= 0) f->ganho = v; else erro(AL_INVALID_VALUE); break;
    case AL_PITCH: if (v > 0) f->tom = v; else erro(AL_INVALID_VALUE); break;
    case AL_REFERENCE_DISTANCE: if (v >= 0) f->ref = v; else erro(AL_INVALID_VALUE); break;
    case AL_ROLLOFF_FACTOR: if (v >= 0) f->rolloff = v; else erro(AL_INVALID_VALUE); break;
    case AL_MAX_DISTANCE: if (v >= 0) f->dist_max = v; else erro(AL_INVALID_VALUE); break;
    case AL_MIN_GAIN: case AL_MAX_GAIN: break;
    default: erro(AL_INVALID_ENUM);
    }
}

void alSource3f(ALuint id, ALenum p, ALfloat x, ALfloat y, ALfloat z)
{
    std::lock_guard<std::mutex> l(E().m);
    Fonte *f = fonte(id);
    if (!f) return;
    if (p == AL_POSITION) { f->p[0] = x; f->p[1] = y; f->p[2] = z; }
    else if (p != AL_VELOCITY) erro(AL_INVALID_ENUM);
}

void alSourcei(ALuint id, ALenum p, ALint v)
{
    std::lock_guard<std::mutex> l(E().m);
    Fonte *f = fonte(id);
    if (!f) return;
    switch (p) {
    case AL_BUFFER:
        if (f->estado == AL_PLAYING || f->estado == AL_PAUSED) { erro(AL_INVALID_OPERATION); break; }
        if (v && !E().buffers.count((ALuint)v)) { erro(AL_INVALID_VALUE); break; }
        f->fila.clear();
        if (v) f->fila.push_back((ALuint)v);
        f->atual = 0;
        f->pos = 0;
        break;
    case AL_SAMPLE_OFFSET: {
        // un cuadro contado desde el principio de la cola
        double resto = v;
        f->atual = 0;
        while (f->atual < f->fila.size()) {
            auto it = E().buffers.find(f->fila[f->atual]);
            unsigned q = it == E().buffers.end() ? 0 : it->second.quadros;
            if (resto < q) break;
            resto -= q;
            f->atual++;
        }
        f->pos = resto;
        break;
    }
    case AL_LOOPING: f->laco = v != 0; break;
    case AL_SOURCE_RELATIVE: f->relativa = v != 0; break;
    default: erro(AL_INVALID_ENUM);
    }
}

void alGetSourcef(ALuint id, ALenum p, ALfloat *v)
{
    std::lock_guard<std::mutex> l(E().m);
    Fonte *f = fonte(id);
    if (!f) return;
    switch (p) {
    case AL_GAIN: *v = f->ganho; break;
    case AL_PITCH: *v = f->tom; break;
    case AL_REFERENCE_DISTANCE: *v = f->ref; break;
    default: erro(AL_INVALID_ENUM);
    }
}

void alGetSourcei(ALuint id, ALenum p, ALint *v)
{
    std::lock_guard<std::mutex> l(E().m);
    Fonte *f = fonte(id);
    if (!f) return;
    switch (p) {
    case AL_SOURCE_STATE: *v = f->estado; break;
    case AL_BUFFERS_QUEUED: *v = (ALint)f->fila.size(); break;
    case AL_BUFFERS_PROCESSED:
        // con bucle no se procesa ninguno; parada, todos
        *v = f->laco ? 0 : (f->estado == AL_STOPPED ? (ALint)f->fila.size() : (ALint)f->atual);
        break;
    case AL_LOOPING: *v = f->laco; break;
    case AL_SOURCE_RELATIVE: *v = f->relativa; break;
    case AL_BUFFER: *v = f->fila.empty() ? 0 : (ALint)f->fila.back(); break;
    default: erro(AL_INVALID_ENUM);
    }
}

void alSourcePlay(ALuint id)
{
    std::lock_guard<std::mutex> l(E().m);
    Fonte *f = fonte(id);
    if (!f) return;
    if (f->estado == AL_STOPPED) { f->atual = 0; f->pos = 0; }   // otra vez desde el principio
    f->estado = AL_PLAYING;
}

void alSourcePause(ALuint id)
{
    std::lock_guard<std::mutex> l(E().m);
    Fonte *f = fonte(id);
    if (f && f->estado == AL_PLAYING) f->estado = AL_PAUSED;
}

void alSourceStop(ALuint id)
{
    std::lock_guard<std::mutex> l(E().m);
    Fonte *f = fonte(id);
    if (f && f->estado != AL_INITIAL) f->estado = AL_STOPPED;
}

void alSourceQueueBuffers(ALuint id, ALsizei n, const ALuint *bufs)
{
    std::lock_guard<std::mutex> l(E().m);
    Fonte *f = fonte(id);
    if (!f) return;
    for (ALsizei i = 0; i < n; i++) {
        if (bufs[i] == 0) continue;   // encolar el 0 no hace nada
        if (!E().buffers.count(bufs[i])) { erro(AL_INVALID_NAME); return; }
    }
    for (ALsizei i = 0; i < n; i++)
        if (bufs[i]) f->fila.push_back(bufs[i]);
}

void alSourceUnqueueBuffers(ALuint id, ALsizei n, ALuint *bufs)
{
    std::lock_guard<std::mutex> l(E().m);
    Fonte *f = fonte(id);
    if (!f) return;
    size_t proc = f->laco ? 0 : (f->estado == AL_STOPPED ? f->fila.size() : f->atual);
    if ((size_t)n > proc) { erro(AL_INVALID_VALUE); return; }
    for (ALsizei i = 0; i < n; i++) bufs[i] = f->fila[(size_t)i];
    f->fila.erase(f->fila.begin(), f->fila.begin() + n);
    f->atual = f->atual >= (size_t)n ? f->atual - (size_t)n : 0;
}

void alGenBuffers(ALsizei n, ALuint *ids)
{
    std::lock_guard<std::mutex> l(E().m);
    for (ALsizei i = 0; i < n; i++) {
        ids[i] = E().prox_buffer++;
        E().buffers[ids[i]] = Buffer();
    }
}

void alDeleteBuffers(ALsizei n, const ALuint *ids)
{
    std::lock_guard<std::mutex> l(E().m);
    for (ALsizei i = 0; i < n; i++) {
        if (!ids[i]) continue;
        for (auto &fp : E().fontes)
            for (ALuint b : fp.second.fila)
                if (b == ids[i]) { erro(AL_INVALID_OPERATION); return; }   // todavía en una cola
        E().buffers.erase(ids[i]);
    }
}

void alBufferData(ALuint id, ALenum fmt, const ALvoid *dados, ALsizei tam, ALsizei freq)
{
    std::lock_guard<std::mutex> l(E().m);
    auto it = E().buffers.find(id);
    if (it == E().buffers.end()) { erro(AL_INVALID_NAME); return; }
    int canais = fmt == AL_FORMAT_MONO16 ? 1 : fmt == AL_FORMAT_STEREO16 ? 2 : 0;
    if (!canais) { erro(AL_INVALID_ENUM); return; }   // Luanti solo manda 16 bits
    if (freq <= 0 || tam < 0) { erro(AL_INVALID_VALUE); return; }
    Buffer &b = it->second;
    b.canais = canais;
    b.freq = freq;
    b.quadros = (unsigned)(tam / (2 * canais));
    b.dados.assign((const short *)dados, (const short *)dados + (size_t)b.quadros * canais);
}

} // extern "C"
