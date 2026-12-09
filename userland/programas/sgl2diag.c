// SPDX-License-Identifier: GPL-3.0-only
/* sgl2diag - diagnóstico de SaguiGL 2.0 por la GPU (D491), para las máquinas reales (el HP dv7: Radeon HD 4500, RV710).
 *
 * Ejecuta, uno tras otro, lo que dice si OpenGL ES 2.0 va bien por la GPU y lo deja TODO en el registro del sistema
 * (cada línea de cada programa como «[sgl2diag N] ...», junto a las del driver «[GPU3D] ...»), así un
 * «dmesg > /home/sgl2diag.txt» basta para saber dónde falla:
 *   1. el estado del 3D (gpu3d) y, con --ligar, pide v4 en /sistema/conf/gpu3d-r600.conf («inicio 28ffc 40», sumado a
 *      lo que ya hubiera) y reenciende el 3D;
 *   2. es20conf por la GPU (la primera vez, la autoprueba v4 de la libsgl contra la CPU: «autoprueba v4 ... BIEN/MAL»);
 *   3. es20demo -d 1..4: cada escena por la CPU y por la GPU, píxeles distintos;
 *   4. es20demo -m 20 por la GPU y por la CPU (ms por cuadro);
 *   5. es20ext (extensiones de D486) por la GPU;
 *   6. con --glmark2, un glmark2-es2 corto (10 escenas de 1 s a 320x240) por la GPU;
 *   7. gpu3d probar --detalle (el detalle del driver: dibujos v4, programas rechazados, vueltas del anillo...).
 * Al final, un resumen con las líneas que importan.
 *
 *   sgl2diag [--ligar] [--intel [--sinc]] [--gcn [--sinc]] [--glmark2]
 * D642: --gcn pide v4 en /sistema/conf/gpu3d-gcn.conf («inicio 28ffc 40», sumado a lo que hubiera; con --sinc además 20:
 * los 16 primeros dibujos v4 se esperan y se anotan con los contadores de la tubería) y reenciende el 3D, para la APU
 * Carrizo (Radeon GCN, 1002:9874).
 * D518: --intel pide v4 en /sistema/conf/gpu3d-intel9.conf («inicio fff0 1000000», sumado a lo que hubiera; con --sinc
 * además 2000000: cada dibujo v4 se espera y se anota) y reenciende el 3D, para Intel Gen9 y Gen12. */
#include "sagui.h"

static int npaso;
static char resumo[48][160];
static int nresumo;

static int contem(const char *s, const char *t)
{
    for (; *s; s++) {
        int i = 0;
        while (t[i] && s[i] == t[i]) i++;
        if (!t[i]) return 1;
    }
    return 0;
}

static void linha(const char *s)
{
    imprimir("%s\n", s);
    registrar("sgl2diag: %s", s);
    if ((contem(s, "autoprueba") || contem(s, "pixeles distintos") || contem(s, "ms por cuadro") || contem(s, "conformidad:") ||
         contem(s, "Score") || contem(s, "MAL") || contem(s, "FALLO") || contem(s, "gpu estado") || contem(s, "v4")) && nresumo < 48)
        copia_texto(resumo[nresumo++], s, sizeof resumo[0]);
}

/* Ejecuta un programa con la salida (y los errores) por un pipe; cada línea va a la pantalla y al registro. */
static int correr(const char *ruta, char *const argv[])
{
    char t[200];
    formatar_texto(t, sizeof t, "== paso %d: %s", ++npaso, ruta);
    for (int i = 1; argv[i]; i++) { size_t n = tam_texto(t); formatar_texto(t + n, sizeof t - n, " %s", argv[i]); }
    linha(t);
    int fds[2];
    if (criar_pipe(fds) < 0) { linha("   (sin pipe)"); return -1; }
    unsigned t0 = tempo_ms();
    duplicar(SAIDA, 20); duplicar(ERROS, 21);
    duplicar(fds[1], SAIDA); duplicar(fds[1], ERROS);
    int pid = executar(ruta, argv);
    duplicar(20, SAIDA); duplicar(21, ERROS);
    fechar(20); fechar(21); fechar(fds[1]);
    if (pid < 0) { fechar(fds[0]); formatar_texto(t, sizeof t, "   no se pudo ejecutar (%d)", pid); linha(t); return -1; }
    char buf[512], l[200];
    int n, k = 0;
    while ((n = ler(fds[0], buf, sizeof buf)) > 0)
        for (int i = 0; i < n; i++) {
            if (buf[i] == '\n' || k == (int)sizeof l - 1) { l[k] = 0; if (k) linha(l); k = 0; if (buf[i] == '\n') continue; }
            if (buf[i] != '\r') l[k++] = buf[i];
        }
    if (k) { l[k] = 0; linha(l); }
    fechar(fds[0]);
    int codigo = 0;
    esperar(pid, &codigo);
    formatar_texto(t, sizeof t, "   (termino con %d en %u ms)", codigo, tempo_ms() - t0);
    linha(t);
    return codigo;
}

/* «inicio REG N» con los bits de v4 en el fichero del driver, conservando lo demás (R6xx/R7xx: 28ffc 40; D518 Intel:
 * fff0 1000000). */
static int pedir_v4_em(const char *fich, const char *pref, unsigned bits)
{
    static char t[4096], o[4200];
    int lp = (int)tam_texto(pref);
    int fd = abrir(fich, ABRIR_LER), n = 0;
    if (fd >= 0) { n = ler(fd, t, sizeof t - 1); fechar(fd); if (n < 0) n = 0; }
    t[n] = 0;
    int k = 0, feito = 0;
    for (char *p = t; *p;) {
        char *f = p;
        while (*f && *f != '\n') f++;
        int len = (int)(f - p);
        if (len >= lp && !compara_texto_n(p, pref, (size_t)lp)) {
            unsigned v = 0;
            for (char *q = p + lp; q < f; q++) {
                char c = *q;
                if (c >= '0' && c <= '9') v = v * 16 + (unsigned)(c - '0');
                else if (c >= 'a' && c <= 'f') v = v * 16 + (unsigned)(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') v = v * 16 + (unsigned)(c - 'A' + 10);
                else break;
            }
            k += formatar_texto(o + k, sizeof o - (size_t)k, "%s%x\n", pref, v | bits);
            feito = 1;
        } else if (len) {
            if (k + len + 2 < (int)sizeof o) { memcpy(o + k, p, (size_t)len); k += len; o[k++] = '\n'; }
        }
        p = *f ? f + 1 : f;
    }
    if (!feito) k += formatar_texto(o + k, sizeof o - (size_t)k, "%s%x\n", pref, bits);
    fd = abrir(fich, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    char m[160];
    if (fd < 0) { formatar_texto(m, sizeof m, "no se puede escribir %s (hace falta ser administrador)", fich); linha(m); return 0; }
    escrever(fd, o, (unsigned)k);
    fechar(fd);
    formatar_texto(m, sizeof m, "%s: v4 pedido (%s... | %x)", fich, pref, bits);
    linha(m);
    return 1;
}
static int pedir_v4(void) { return pedir_v4_em("/sistema/conf/gpu3d-r600.conf", "inicio 28ffc ", 0x40u); }

int principal(int argc, char **argv)
{
    int ligar = 0, glmark = 0, intel = 0, sinc = 0, gcn = 0;
    for (int i = 1; i < argc; i++) {
        if (!compara_texto(argv[i], "--ligar")) ligar = 1;
        else if (!compara_texto(argv[i], "--intel")) intel = 1;
        else if (!compara_texto(argv[i], "--gcn")) gcn = 1;
        else if (!compara_texto(argv[i], "--sinc")) sinc = 1;
        else if (!compara_texto(argv[i], "--glmark2")) glmark = 1;
        else { imprimir("uso: sgl2diag [--ligar] [--intel [--sinc]] [--gcn [--sinc]] [--glmark2]\n"); return 2; }
    }
    linha("SaguiGL 2.0 por la GPU (D491): diagnostico; al terminar, dmesg > /home/sgl2diag.txt");
    char *g0[] = { "gpu3d", NULL };
    correr("/bin/gpu3d", g0);
    if ((ligar && !intel && !gcn && pedir_v4()) ||
        (gcn && pedir_v4_em("/sistema/conf/gpu3d-gcn.conf", "inicio 28ffc ", 0x40u | (sinc ? 0x20u : 0u))) ||
        (intel && pedir_v4_em("/sistema/conf/gpu3d-intel9.conf", "inicio fff0 ", 0x1000000u | (sinc ? 0x2000000u : 0u)))) {
        char *ap[] = { "gpu3d", "apagar", NULL }, *en[] = { "gpu3d", "encender", NULL };
        correr("/bin/gpu3d", ap);
        correr("/bin/gpu3d", en);
        correr("/bin/gpu3d", g0);
    }
    char *c1[] = { "es20conf", NULL };
    correr("/bin/es20conf", c1);
    for (int n = 1; n <= 4; n++) {
        char num[4] = { (char)('0' + n), 0, 0, 0 };
        char *d[] = { "es20demo", "-d", num, NULL };
        correr("/apps/bin/es20demo", d);
    }
    char *m1[] = { "es20demo", "-m", "20", NULL }, *m2[] = { "es20demo", "-m", "20", "--cpu", NULL };
    correr("/apps/bin/es20demo", m1);
    correr("/apps/bin/es20demo", m2);
    char *x1[] = { "es20ext", NULL };
    correr("/bin/es20ext", x1);
    if (glmark) {
        char *gm[] = { "glmark2-es2", "-s", "320x240",
                       "-b", "build:use-vbo=true:duration=1", "-b", "texture:texture-filter=mipmap:duration=1",
                       "-b", "shading:shading=phong:duration=1", "-b", "bump:bump-render=normals:duration=1",
                       "-b", "effect2d:kernel=0,1,0;1,-4,1;0,1,0;:duration=1", "-b", "pulsar:duration=1",
                       "-b", "desktop:effect=blur:duration=1", "-b", "jellyfish:duration=1",
                       "-b", "conditionals:fragment-steps=5:duration=1", "-b", "loop:fragment-steps=5:duration=1", NULL };
        correr("/apps/bin/glmark2-es2", gm);
    }
    char *pr[] = { "gpu3d", "probar", "--detalle", NULL };
    correr("/bin/gpu3d", pr);
    linha("== resumen");
    for (int i = 0; i < nresumo; i++) { imprimir("  %s\n", resumo[i]); registrar("sgl2diag resumen: %s", resumo[i]); }
    linha("fin: dmesg > /home/sgl2diag.txt (las lineas [GPU3D] dicen lo del driver)");
    return 0;
}
