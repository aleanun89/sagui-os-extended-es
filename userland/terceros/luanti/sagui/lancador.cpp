// SPDX-License-Identifier: GPL-3.0-or-later
/* lancador.cpp - la entrada de Luanti en SaguiOS (D675): principal() prepara la carpeta de datos y llama al main() de upstream.
 *
 * La primera vez copia /apps/luanti/minetest.conf (valores para dibujar por la CPU) a ~/.minetest/: a partir de ahí manda el
 * del usuario y no se vuelve a tocar. Los errores, avisos y acciones van también al registro del sistema (la ventana tapa el
 * terminal y debug.txt se queda en el disco), y cada 5 s una línea de medidas con los cuadros por segundo. */
#include "lancador.h"
#include "log_internal.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <signal.h>
#include <sys/stat.h>
#include <ucontext.h>
#include <time.h>

extern "C" void registrar(const char *fmt, ...);
extern "C" unsigned memoria_total(void);                       // bytes del malloc de este programa
extern "C" int info_sistema(int tipo, void *b, unsigned n);    // tipo 1, INFO_MEMORIA (kernel/inc/abi.h)
extern "C" const char *sagui_sdl2_nome;
int main(int argc, char **argv);

namespace {
class SaidaRegistro : public ICombinedLogOutput {
public:
	void logRaw(LogLevel, std::string_view linha) override
	{
		registrar("[LUANTI] %s", std::string(linha.substr(0, 400)).c_str());
	}
};
SaidaRegistro saida_registro;

double agora()
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

/* Un fallo de memoria deja en el registro dónde fue y las direcciones de código que hay en la pila (luanti.elf y addr2line
 * dicen qué función es), y el proceso acaba como siempre. */
void rastro(int sinal, siginfo_t *info, void *contexto)
{
	const auto *uc = static_cast<const ucontext_t *>(contexto);
	const auto *sp = reinterpret_cast<const unsigned *>(uc->uc_mcontext.gregs[REG_UESP]);
	registrar("[LUANTI] senal %d en %x, direccion %p", sinal, (unsigned)uc->uc_mcontext.gregs[REG_EIP], info->si_addr);
	const unsigned base = 0x80000000u, fim = reinterpret_cast<unsigned>(&rastro) | 0xFFFFFFu;
	char linha[400];
	int n = 0;
	for (int i = 0, vistos = 0; i < 600 && vistos < 32 && ((unsigned)(sp + i) & 0xFFFFF) != 0xFFFFC; i++)
		if (sp[i] > base && sp[i] < fim) { n += snprintf(linha + n, sizeof linha - n, " %x", sp[i]); vistos++; }
	registrar("[LUANTI] pila%s", n ? linha : " vacia");
	signal(sinal, SIG_DFL);
}

void copiar_se_falta(const char *origem, const std::string &destino)
{
	FILE *d = fopen(destino.c_str(), "rb");
	if (d) { fclose(d); return; }
	FILE *o = fopen(origem, "rb");
	if (!o) { registrar("[LUANTI] falta %s", origem); return; }
	d = fopen(destino.c_str(), "wb");
	if (!d) { registrar("[LUANTI] no se puede escribir %s", destino.c_str()); fclose(o); return; }
	char b[4096];
	size_t n;
	while ((n = fread(b, 1, sizeof b, o)) > 0) fwrite(b, 1, n, d);
	fclose(d);
	fclose(o);
}
}

// registrar() no sabe de coma flotante: se escribe antes en un búfer.
static void medida(const char *fmt, ...)
{
	char b[200];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	registrar("[LUANTI] MEDIDA %s", b);
	if (const char *f = getenv("LUANTI_MEDIDAS")) {            // además, a un fichero (medir.sh en una máquina real)
		if (FILE *a = fopen(f, "a")) { fprintf(a, "%s\n", b); fclose(a); }
	}
}

void sagui_medida(unsigned long long desenho_us, float alcance, float x, float y, float z, float giro, float inclinacao)
{
	static double inicio;
	static unsigned quadros;
	static unsigned long long soma;
	double t = agora();
	if (inicio == 0) { inicio = t; medida("primer_cuadro_s %.1f", t - sagui_arranque); return; }
	quadros++;
	soma += desenho_us;
	if (t - inicio < 5) return;
	medida("fps %.1f dibujo_ms %.1f vision %.0f pos %.1f,%.1f,%.1f", quadros / (t - inicio),
		soma / 1000.0 / quadros, alcance, x, y, z);
	medida("camara %.1f,%.1f", giro, inclinacao);
	unsigned m[4] = {};                                        // info_memoria_t: total, gestionada, libre y usada, en KB
	if (info_sistema(1, m, sizeof m) >= 0) medida("ram_kb %u libre_kb %u", memoria_total() / 1024, m[2]);
	inicio = t;
	quadros = 0;
	soma = 0;
}

double sagui_arranque;

extern "C" int principal(int argc, char **argv)
{
	sagui_arranque = agora();
	sagui_sdl2_nome = "LUANTI";
	if (!getenv("HOME")) setenv("HOME", "/home", 1);
	std::string pasta = std::string(getenv("HOME")) + "/.minetest";
	mkdir(pasta.c_str(), 0755);
	copiar_se_falta("/apps/luanti/minetest.conf", pasta + "/minetest.conf");
	g_logger.addOutputMaxLevel(&saida_registro, getenv("LUANTI_INFO") ? LL_INFO : LL_ACTION);
	struct sigaction sa = {};
	sa.sa_sigaction = rastro;
	sa.sa_flags = SA_SIGINFO;
	sigaction(SIGSEGV, &sa, nullptr);
	if (!sagui_sqlite_hilos()) { registrar("[LUANTI] SQLite sin cerrojos: no se sigue"); exit(1); }
	exit(main(argc, argv));
}
