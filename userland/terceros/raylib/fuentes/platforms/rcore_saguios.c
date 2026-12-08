/**********************************************************************************************
*
*   rcore_saguios - Funciones de ventana, dispositivo gráfico y entrada para SaguiOS (D639)
*
*   PLATFORM: SAGUIOS
*       Una ventana del sistema de ventanas de SaguiOS (libsagui) con un contexto de OpenGL ES 2.0 de la SaguiGL 2.0
*       por EGL. Es una plataforma nueva de raylib, escrita para SaguiOS sobre rcore_template.c (zlib, como raylib).
*
*   LIMITACIONES:
*       - Una sola ventana y un solo monitor. Sin mandos ni pantalla táctil (todavía).
*       - SetWindowSize/SetWindowPosition/SetWindowIcon y similares avisan de que no están disponibles.
*       - Los códigos de teclado salen del mapa de teclas pulsadas del kernel (conjunto 1 de códigos de rastreo): el
*         teclado es físico, no depende de la distribución; los caracteres (GetCharPressed) vienen de los eventos.
*
*   Todo lo que toca la libsagui está en saguios_janela.c: sus cabeceras chocan con las de raylib.
*
*   LICENSE: zlib/libpng (la de raylib)
*
*   Copyright (c) 2013-2024 Ramon Santamaria (@raysan5) and contributors (raylib)
*   Adaptación a SaguiOS: SaguiOS (SAGUI: nuevo fichero, se marca según pide la zlib)
*
*   This software is provided "as-is", without any express or implied warranty. In no event
*   will the authors be held liable for any damages arising from the use of this software.
*
*   Permission is granted to anyone to use this software for any purpose, including commercial
*   applications, and to alter it and redistribute it freely, subject to the following restrictions:
*
*     1. The origin of this software must not be misrepresented; you must not claim that you
*     wrote the original software. If you use this software in a product, an acknowledgment
*     in the product documentation would be appreciated but is not required.
*
*     2. Altered source versions must be plainly marked as such, and must not be misrepresented
*     as being the original software.
*
*     3. This notice may not be removed or altered from any source distribution.
*
**********************************************************************************************/

#include <EGL/egl.h>

#include "saguios_janela.h"

//----------------------------------------------------------------------------------
// Types and Structures Definition
//----------------------------------------------------------------------------------
typedef struct {
    void *janela;                       // jan_t* de la libsagui (opaco)
    EGLDisplay device;
    EGLSurface surface;
    EGLContext context;
    EGLConfig config;
    bool cursorLocked;                  // DisableCursor: ratón capturado, con desplazamientos
    char sueltaPendiente[MAX_MOUSE_BUTTONS];   // un clic más corto que un cuadro: se ve pulsado en este y se suelta en el siguiente
    char botonPulsadoEnCuadro[MAX_MOUSE_BUTTONS];
    char tecleoRapido[MAX_KEYBOARD_KEYS];   // teclas que llegaron como evento y aún no se vieron pulsadas en un cuadro
} PlatformData;

extern CoreData CORE;                   // Global CORE state context

static PlatformData platform = { 0 };

// Código de rastreo (conjunto 1; las extendidas con 0x80 | código) -> tecla de raylib
static short mapaRastreo[256];

static void IniciarMapaRastreo(void)
{
    static const char fila1[] = "QWERTYUIOP", fila2[] = "ASDFGHJKL", fila3[] = "ZXCVBNM";
    memset(mapaRastreo, 0, sizeof(mapaRastreo));
    for (int i = 0; fila1[i]; i++) mapaRastreo[0x10 + i] = fila1[i];            // KEY_Q ... = letras mayúsculas ASCII
    for (int i = 0; fila2[i]; i++) mapaRastreo[0x1E + i] = fila2[i];
    for (int i = 0; fila3[i]; i++) mapaRastreo[0x2C + i] = fila3[i];
    for (int i = 0; i < 9; i++) mapaRastreo[0x02 + i] = KEY_ONE + i;
    mapaRastreo[0x0B] = KEY_ZERO;
    mapaRastreo[0x01] = KEY_ESCAPE;      mapaRastreo[0x0C] = KEY_MINUS;       mapaRastreo[0x0D] = KEY_EQUAL;
    mapaRastreo[0x0E] = KEY_BACKSPACE;   mapaRastreo[0x0F] = KEY_TAB;         mapaRastreo[0x1A] = KEY_LEFT_BRACKET;
    mapaRastreo[0x1B] = KEY_RIGHT_BRACKET; mapaRastreo[0x1C] = KEY_ENTER;     mapaRastreo[0x1D] = KEY_LEFT_CONTROL;
    mapaRastreo[0x27] = KEY_SEMICOLON;   mapaRastreo[0x28] = KEY_APOSTROPHE;  mapaRastreo[0x29] = KEY_GRAVE;
    mapaRastreo[0x2A] = KEY_LEFT_SHIFT;  mapaRastreo[0x2B] = KEY_BACKSLASH;   mapaRastreo[0x33] = KEY_COMMA;
    mapaRastreo[0x34] = KEY_PERIOD;      mapaRastreo[0x35] = KEY_SLASH;       mapaRastreo[0x36] = KEY_RIGHT_SHIFT;
    mapaRastreo[0x37] = KEY_KP_MULTIPLY; mapaRastreo[0x38] = KEY_LEFT_ALT;    mapaRastreo[0x39] = KEY_SPACE;
    mapaRastreo[0x3A] = KEY_CAPS_LOCK;   mapaRastreo[0x45] = KEY_NUM_LOCK;    mapaRastreo[0x46] = KEY_SCROLL_LOCK;
    for (int i = 0; i < 10; i++) mapaRastreo[0x3B + i] = KEY_F1 + i;
    mapaRastreo[0x57] = KEY_F11;         mapaRastreo[0x58] = KEY_F12;
    mapaRastreo[0x47] = KEY_KP_7;        mapaRastreo[0x48] = KEY_KP_8;        mapaRastreo[0x49] = KEY_KP_9;
    mapaRastreo[0x4A] = KEY_KP_SUBTRACT; mapaRastreo[0x4B] = KEY_KP_4;        mapaRastreo[0x4C] = KEY_KP_5;
    mapaRastreo[0x4D] = KEY_KP_6;        mapaRastreo[0x4E] = KEY_KP_ADD;      mapaRastreo[0x4F] = KEY_KP_1;
    mapaRastreo[0x50] = KEY_KP_2;        mapaRastreo[0x51] = KEY_KP_3;        mapaRastreo[0x52] = KEY_KP_0;
    mapaRastreo[0x53] = KEY_KP_DECIMAL;
    // Extendidas (E0 xx)
    mapaRastreo[0x80 | 0x1C] = KEY_KP_ENTER;  mapaRastreo[0x80 | 0x1D] = KEY_RIGHT_CONTROL;
    mapaRastreo[0x80 | 0x35] = KEY_KP_DIVIDE; mapaRastreo[0x80 | 0x38] = KEY_RIGHT_ALT;
    mapaRastreo[0x80 | 0x47] = KEY_HOME;      mapaRastreo[0x80 | 0x48] = KEY_UP;
    mapaRastreo[0x80 | 0x49] = KEY_PAGE_UP;   mapaRastreo[0x80 | 0x4B] = KEY_LEFT;
    mapaRastreo[0x80 | 0x4D] = KEY_RIGHT;     mapaRastreo[0x80 | 0x4F] = KEY_END;
    mapaRastreo[0x80 | 0x50] = KEY_DOWN;      mapaRastreo[0x80 | 0x51] = KEY_PAGE_DOWN;
    mapaRastreo[0x80 | 0x52] = KEY_INSERT;    mapaRastreo[0x80 | 0x53] = KEY_DELETE;
    mapaRastreo[0x80 | 0x5B] = KEY_LEFT_SUPER; mapaRastreo[0x80 | 0x5C] = KEY_RIGHT_SUPER;
}

//----------------------------------------------------------------------------------
// Module Internal Functions Declaration
//----------------------------------------------------------------------------------
int InitPlatform(void);
void ClosePlatform(void);

static void AplicarTamanho(int ancho, int alto)
{
    // La superficie EGL sigue al búfer nuevo de la ventana en eglQuerySurface (y en eglSwapBuffers): hay que pedirlo ya, antes de dibujar,
    // porque con la ventana más pequeña el contexto escribiría con el tamaño y el puntero viejos (fallo de página al salir de pantalla completa)
    EGLint tamanoEgl = 0;
    if (platform.surface) eglQuerySurface(platform.device, platform.surface, EGL_WIDTH, &tamanoEgl);
    CORE.Window.screen.width = ancho;
    CORE.Window.screen.height = alto;
    CORE.Window.render.width = ancho;
    CORE.Window.render.height = alto;
    CORE.Window.currentFbo.width = ancho;
    CORE.Window.currentFbo.height = alto;
}

//----------------------------------------------------------------------------------
// Module Functions Definition: Window and Graphics Device
//----------------------------------------------------------------------------------

bool WindowShouldClose(void)
{
    if (CORE.Window.ready) return CORE.Window.shouldClose;
    else return true;
}

// Pantalla completa: el sistema amplía la ventana y manda el nuevo tamaño
void ToggleFullscreen(void)
{
    bool ligar = !CORE.Window.fullscreen;
    if (sgr_tela_cheia(platform.janela, ligar))
    {
        int l, a;
        sgr_tamanho(platform.janela, &l, &a);
        CORE.Window.fullscreen = ligar;
        if (ligar) CORE.Window.flags |= FLAG_FULLSCREEN_MODE;
        else CORE.Window.flags &= ~FLAG_FULLSCREEN_MODE;
        AplicarTamanho(l, a);
        SetupViewport(l, a);
        CORE.Window.resizedLastFrame = true;
    }
    else TRACELOG(LOG_WARNING, "SAGUIOS: el sistema no aceptó el cambio de pantalla completa");
}

void ToggleBorderlessWindowed(void) { ToggleFullscreen(); }
void MaximizeWindow(void) { TRACELOG(LOG_WARNING, "MaximizeWindow() not available on target platform"); }
void MinimizeWindow(void) { TRACELOG(LOG_WARNING, "MinimizeWindow() not available on target platform"); }
void RestoreWindow(void) { TRACELOG(LOG_WARNING, "RestoreWindow() not available on target platform"); }
void SetWindowState(unsigned int flags)
{
    if (flags & FLAG_FULLSCREEN_MODE) { if (!CORE.Window.fullscreen) ToggleFullscreen(); }
    else TRACELOG(LOG_WARNING, "SetWindowState() not available on target platform");
}
void ClearWindowState(unsigned int flags)
{
    if (flags & FLAG_FULLSCREEN_MODE) { if (CORE.Window.fullscreen) ToggleFullscreen(); }
    else TRACELOG(LOG_WARNING, "ClearWindowState() not available on target platform");
}
void SetWindowIcon(Image image) { TRACELOG(LOG_WARNING, "SetWindowIcon() not available on target platform"); }
void SetWindowIcons(Image *images, int count) { TRACELOG(LOG_WARNING, "SetWindowIcons() not available on target platform"); }
void SetWindowTitle(const char *title) { CORE.Window.title = title; }
void SetWindowPosition(int x, int y) { TRACELOG(LOG_WARNING, "SetWindowPosition() not available on target platform"); }
void SetWindowMonitor(int monitor) { TRACELOG(LOG_WARNING, "SetWindowMonitor() not available on target platform"); }
void SetWindowMinSize(int width, int height) { CORE.Window.screenMin.width = width; CORE.Window.screenMin.height = height; }
void SetWindowMaxSize(int width, int height) { CORE.Window.screenMax.width = width; CORE.Window.screenMax.height = height; }
void SetWindowSize(int width, int height) { TRACELOG(LOG_WARNING, "SetWindowSize() not available on target platform"); }
void SetWindowOpacity(float opacity) { TRACELOG(LOG_WARNING, "SetWindowOpacity() not available on target platform"); }
void SetWindowFocused(void) { }
void *GetWindowHandle(void) { return platform.janela; }

int GetMonitorCount(void) { return 1; }
int GetCurrentMonitor(void) { return 0; }
Vector2 GetMonitorPosition(int monitor) { return (Vector2){ 0, 0 }; }
int GetMonitorWidth(int monitor) { return CORE.Window.display.width; }
int GetMonitorHeight(int monitor) { return CORE.Window.display.height; }
int GetMonitorPhysicalWidth(int monitor) { return 0; }
int GetMonitorPhysicalHeight(int monitor) { return 0; }
int GetMonitorRefreshRate(int monitor) { return 60; }
const char *GetMonitorName(int monitor) { return "SaguiOS"; }
Vector2 GetWindowPosition(void) { return (Vector2){ 0, 0 }; }
Vector2 GetWindowScaleDPI(void) { return (Vector2){ 1.0f, 1.0f }; }

void SetClipboardText(const char *text) { sgr_copiar_texto(text); }
const char *GetClipboardText(void) { return sgr_colar_texto(); }

void ShowCursor(void)
{
    sgr_cursor_visivel(platform.janela, 1);
    CORE.Input.Mouse.cursorHidden = false;
}

void HideCursor(void)
{
    sgr_cursor_visivel(platform.janela, 0);
    CORE.Input.Mouse.cursorHidden = true;
}

// Suelta el ratón: vuelve el puntero del sistema
void EnableCursor(void)
{
    if (platform.cursorLocked) sgr_captura(platform.janela, 0);
    platform.cursorLocked = false;
    ShowCursor();
}

// Ratón capturado: llegan desplazamientos crudos (la posición se acumula, como en GLFW con el cursor desactivado)
void DisableCursor(void)
{
    sgr_captura(platform.janela, 1);
    platform.cursorLocked = true;
    HideCursor();
}

void SwapScreenBuffer(void)
{
    eglSwapBuffers(platform.device, platform.surface);
}

//----------------------------------------------------------------------------------
// Module Functions Definition: Misc
//----------------------------------------------------------------------------------

double GetTime(void)
{
    struct timespec ts = { 0 };
    clock_gettime(CLOCK_MONOTONIC, &ts);
    unsigned long long int nanoSeconds = (unsigned long long int)ts.tv_sec*1000000000LLU + (unsigned long long int)ts.tv_nsec;
    return (double)(nanoSeconds - CORE.Time.base)*1e-9;
}

void OpenURL(const char *url)
{
    TRACELOG(LOG_WARNING, "OpenURL() not available on target platform");
}

//----------------------------------------------------------------------------------
// Module Functions Definition: Inputs
//----------------------------------------------------------------------------------

int SetGamepadMappings(const char *mappings) { return 0; }

void SetMousePosition(int x, int y)
{
    CORE.Input.Mouse.currentPosition = (Vector2){ (float)x, (float)y };
    CORE.Input.Mouse.previousPosition = CORE.Input.Mouse.currentPosition;
}

void SetMouseCursor(int cursor) { CORE.Input.Mouse.cursor = cursor; }

const char *GetKeyName(int key)
{
    static char nombre[2];
    if ((key >= 32) && (key < 127)) { nombre[0] = (char)key; nombre[1] = 0; return nombre; }
    return "";
}

// Tecla de raylib de un evento de teclado de SaguiOS (carácter Latin-1 o 0x100 y más para las especiales). 0 = ninguna.
// Sirve para no perder las pulsaciones más cortas que un cuadro: el mapa de teclas pulsadas del kernel solo dice lo que está
// pulsado ahora, y un toque breve (o un cuadro lento) pasaría entre dos lecturas.
static int TeclaDeEvento(unsigned t)
{
    switch (t)
    {
        case 0x100: return KEY_UP;
        case 0x101: return KEY_DOWN;
        case 0x102: return KEY_LEFT;
        case 0x103: return KEY_RIGHT;
        case 0x104: return KEY_HOME;
        case 0x105: return KEY_END;
        case 0x106: return KEY_PAGE_UP;
        case 0x107: return KEY_PAGE_DOWN;
        case 0x108: return KEY_INSERT;
        case 0x109: return KEY_DELETE;
        case 0x116: case 27: return KEY_ESCAPE;
        case 8: return KEY_BACKSPACE;
        case 9: return KEY_TAB;
        case 10: case 13: return KEY_ENTER;
        default: break;
    }
    if ((t >= 0x10A) && (t <= 0x115)) return KEY_F1 + (int)(t - 0x10A);      // F1 a F12
    if ((t >= 'a') && (t <= 'z')) return (int)(t - 'a' + 'A');
    if ((t >= 'A') && (t <= 'Z')) return (int)t;
    if ((t >= '0') && (t <= '9')) return (int)t;
    if (t == ' ') return KEY_SPACE;
    switch (t)
    {
        case ',': return KEY_COMMA;  case '.': return KEY_PERIOD;  case '-': return KEY_MINUS;  case '=': return KEY_EQUAL;
        case '/': return KEY_SLASH;  case ';': return KEY_SEMICOLON;  case '\'': return KEY_APOSTROPHE;
        case '[': return KEY_LEFT_BRACKET;  case ']': return KEY_RIGHT_BRACKET;  case '`': return KEY_GRAVE;  case '\\': return KEY_BACKSLASH;
        default: return 0;
    }
}

static void EncolarCaracter(unsigned c)
{
    if ((c < 32) || (c == 127)) return;
    if (CORE.Input.Keyboard.charPressedQueueCount < MAX_CHAR_PRESSED_QUEUE)
    {
        CORE.Input.Keyboard.charPressedQueue[CORE.Input.Keyboard.charPressedQueueCount] = (int)c;
        CORE.Input.Keyboard.charPressedQueueCount++;
    }
}

static void PonerTecla(int tecla, int estado)
{
    if ((tecla <= 0) || (tecla >= MAX_KEYBOARD_KEYS)) return;
    if (estado && !CORE.Input.Keyboard.currentKeyState[tecla])
    {
        if (CORE.Input.Keyboard.keyPressedQueueCount < MAX_KEY_PRESSED_QUEUE)
        {
            CORE.Input.Keyboard.keyPressedQueue[CORE.Input.Keyboard.keyPressedQueueCount] = tecla;
            CORE.Input.Keyboard.keyPressedQueueCount++;
        }
    }
    CORE.Input.Keyboard.currentKeyState[tecla] = (char)estado;
}

void PollInputEvents(void)
{
#if defined(SUPPORT_GESTURES_SYSTEM)
    UpdateGestures();
#endif

    CORE.Input.Keyboard.keyPressedQueueCount = 0;
    CORE.Input.Keyboard.charPressedQueueCount = 0;
    for (int i = 0; i < MAX_KEYBOARD_KEYS; i++) CORE.Input.Keyboard.keyRepeatInFrame[i] = 0;

    CORE.Input.Gamepad.lastButtonPressed = 0;
    CORE.Window.resizedLastFrame = false;

    for (int i = 0; i < MAX_KEYBOARD_KEYS; i++) CORE.Input.Keyboard.previousKeyState[i] = CORE.Input.Keyboard.currentKeyState[i];
    for (int i = 0; i < MAX_MOUSE_BUTTONS; i++) CORE.Input.Mouse.previousButtonState[i] = CORE.Input.Mouse.currentButtonState[i];
    for (int i = 0; i < MAX_TOUCH_POINTS; i++) CORE.Input.Touch.previousTouchState[i] = CORE.Input.Touch.currentTouchState[i];

    CORE.Input.Mouse.currentWheelMove = (Vector2){ 0.0f, 0.0f };
    // Los botones del ratón: la pulsación y la suelta de un clic rápido pueden llegar juntas (un cuadro dura más que el clic): la suelta
    // se aplaza al cuadro siguiente para que raylib vea «pulsado» y luego «soltado»
    for (int i = 0; i < MAX_MOUSE_BUTTONS; i++)
    {
        platform.botonPulsadoEnCuadro[i] = 0;
        if (platform.sueltaPendiente[i]) { CORE.Input.Mouse.currentButtonState[i] = 0; platform.sueltaPendiente[i] = 0; }
    }
    CORE.Input.Mouse.previousPosition = CORE.Input.Mouse.currentPosition;

    // Eventos de la ventana: ratón, caracteres, tamaño, cierre
    sgr_ev_t e;
    while (sgr_evento(platform.janela, &e))
    {
        switch (e.tipo)
        {
            case SGR_MOVER:
                if (!platform.cursorLocked)
                    CORE.Input.Mouse.currentPosition = (Vector2){ (float)e.x, (float)e.y };
                CORE.Input.Mouse.cursorOnScreen = true;
                break;
            case SGR_MOVER_CRU:
                CORE.Input.Mouse.currentPosition.x += (float)e.x;
                CORE.Input.Mouse.currentPosition.y += (float)e.y;
                break;
            case SGR_CAPTURA_SOLTA:
                platform.cursorLocked = false;       // el sistema la soltó (Ctrl+Alt, perdió el foco...)
                CORE.Input.Mouse.cursorHidden = false;
                sgr_cursor_visivel(platform.janela, 1);
                break;
            case SGR_BOTAO_ABAIXO:
                if (e.botao < MAX_MOUSE_BUTTONS) { CORE.Input.Mouse.currentButtonState[e.botao] = 1; platform.botonPulsadoEnCuadro[e.botao] = 1; }
                break;
            case SGR_BOTAO_ACIMA:
                if (e.botao < MAX_MOUSE_BUTTONS)
                {
                    if (platform.botonPulsadoEnCuadro[e.botao] && !CORE.Input.Mouse.previousButtonState[e.botao]) platform.sueltaPendiente[e.botao] = 1;
                    else CORE.Input.Mouse.currentButtonState[e.botao] = 0;
                }
                break;
            case SGR_RODA: CORE.Input.Mouse.currentWheelMove.y += (float)e.y; break;
            case SGR_RODA_H: CORE.Input.Mouse.currentWheelMove.x += (float)e.x; break;
            case SGR_CARACTER:
            {
                EncolarCaracter(e.tecla);
                int k = TeclaDeEvento(e.tecla);
                if ((k > 0) && (k < MAX_KEYBOARD_KEYS)) platform.tecleoRapido[k] = 1;
            }
            break;
            case SGR_FECHAR: CORE.Window.shouldClose = true; break;
            case SGR_TAMANHO:
                AplicarTamanho(e.x, e.y);
                SetupViewport(e.x, e.y);
                CORE.Window.resizedLastFrame = true;
                CORE.Window.fullscreen = (e.x >= CORE.Window.display.width) && (e.y >= CORE.Window.display.height);
                break;
            default: break;
        }
    }
    CORE.Input.Touch.position[0] = CORE.Input.Mouse.currentPosition;

    // Teclas: el mapa de teclas pulsadas del kernel (sin foco, todo suelto)
    unsigned char mapa[32] = { 0 };
    int foco = sgr_teclas(mapa);
    for (int sc = 1; sc < 256; sc++)
    {
        int tecla = mapaRastreo[sc];
        if (!tecla) continue;
        int pulsada = foco && (((mapa[sc >> 3] >> (sc & 7)) & 1) != 0);
        if (platform.tecleoRapido[tecla]) pulsada = 1;      // llegó como evento: se ve pulsada en este cuadro
        PonerTecla(tecla, pulsada);
    }
    // Las teclas de evento sin código de rastreo conocido (o con él): pulsadas este cuadro y sueltas en el siguiente
    for (int k = 0; k < MAX_KEYBOARD_KEYS; k++)
    {
        if (platform.tecleoRapido[k]) { PonerTecla(k, 1); platform.tecleoRapido[k] = 0; }
    }

    if (CORE.Input.Keyboard.exitKey && CORE.Input.Keyboard.currentKeyState[CORE.Input.Keyboard.exitKey])
        CORE.Window.shouldClose = true;
}

//----------------------------------------------------------------------------------
// Module Internal Functions Definition
//----------------------------------------------------------------------------------

int InitPlatform(void)
{
    IniciarMapaRastreo();

    // Pantalla completa pedida antes de abrir: se abre y se pide
    bool pedirCompleta = (CORE.Window.flags & FLAG_FULLSCREEN_MODE) != 0;
    CORE.Window.display.width = 1024;           // se corrige si el sistema da la pantalla completa
    CORE.Window.display.height = 768;

    platform.janela = sgr_abrir(CORE.Window.title ? CORE.Window.title : "raylib", CORE.Window.screen.width, CORE.Window.screen.height,
        (CORE.Window.flags & FLAG_WINDOW_RESIZABLE) != 0);
    if (!platform.janela)
    {
        TRACELOG(LOG_FATAL, "PLATFORM: SaguiOS no abrió la ventana");
        return -1;
    }
    if (pedirCompleta)
    {
        if (sgr_tela_cheia(platform.janela, 1))
        {
            int l, a;
            sgr_tamanho(platform.janela, &l, &a);
            CORE.Window.display.width = l;
            CORE.Window.display.height = a;
            CORE.Window.screen.width = l;
            CORE.Window.screen.height = a;
            CORE.Window.fullscreen = true;
        }
        else CORE.Window.flags &= ~FLAG_FULLSCREEN_MODE;
    }

    EGLint samples = 0, sampleBuffer = 0;
    const EGLint framebufferAttribs[] =
    {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_DEPTH_SIZE, 24,
        EGL_SAMPLE_BUFFERS, sampleBuffer,
        EGL_SAMPLES, samples,
        EGL_NONE
    };
    const EGLint contextAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLint numConfigs = 0;

    platform.device = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (platform.device == EGL_NO_DISPLAY) { TRACELOG(LOG_WARNING, "DISPLAY: Failed to initialize EGL device"); return -1; }
    if (eglInitialize(platform.device, NULL, NULL) == EGL_FALSE) { TRACELOG(LOG_WARNING, "DISPLAY: Failed to initialize EGL device"); return -1; }
    eglChooseConfig(platform.device, framebufferAttribs, &platform.config, 1, &numConfigs);
    if (numConfigs < 1) { TRACELOG(LOG_WARNING, "DISPLAY: no EGL config"); return -1; }
    eglBindAPI(EGL_OPENGL_ES_API);
    platform.context = eglCreateContext(platform.device, platform.config, EGL_NO_CONTEXT, contextAttribs);
    if (platform.context == EGL_NO_CONTEXT) { TRACELOG(LOG_WARNING, "DISPLAY: Failed to create EGL context"); return -1; }
    platform.surface = eglCreateWindowSurface(platform.device, platform.config, (EGLNativeWindowType)platform.janela, NULL);
    if (platform.surface == EGL_NO_SURFACE) { TRACELOG(LOG_WARNING, "DISPLAY: Failed to create EGL surface"); return -1; }
    if (eglMakeCurrent(platform.device, platform.surface, platform.surface, platform.context) == EGL_FALSE)
    {
        TRACELOG(LOG_FATAL, "PLATFORM: Failed to initialize graphics device");
        return -1;
    }

    // El tamaño real de la ventana (el sistema puede haberla ajustado)
    int l, a;
    sgr_tamanho(platform.janela, &l, &a);
    AplicarTamanho(l, a);
    CORE.Window.ready = true;
    CORE.Window.renderOffset.x = 0;
    CORE.Window.renderOffset.y = 0;

    TRACELOG(LOG_INFO, "DISPLAY: Device initialized successfully");
    TRACELOG(LOG_INFO, "    > Display size: %i x %i", CORE.Window.display.width, CORE.Window.display.height);
    TRACELOG(LOG_INFO, "    > Screen size:  %i x %i", CORE.Window.screen.width, CORE.Window.screen.height);
    TRACELOG(LOG_INFO, "    > Render size:  %i x %i", CORE.Window.render.width, CORE.Window.render.height);

    rlLoadExtensions((void *)eglGetProcAddress);

    InitTimer();
    CORE.Storage.basePath = GetWorkingDirectory();
    sgr_mostrar(platform.janela);

    TRACELOG(LOG_INFO, "PLATFORM: SAGUIOS: Initialized successfully");
    return 0;
}

void ClosePlatform(void)
{
    if (platform.device != EGL_NO_DISPLAY && platform.device != 0)
    {
        eglMakeCurrent(platform.device, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (platform.surface) eglDestroySurface(platform.device, platform.surface);
        if (platform.context) eglDestroyContext(platform.device, platform.context);
        eglTerminate(platform.device);
    }
    if (platform.cursorLocked) sgr_captura(platform.janela, 0);
    if (platform.janela) sgr_fechar(platform.janela);
    platform.janela = 0;
}
