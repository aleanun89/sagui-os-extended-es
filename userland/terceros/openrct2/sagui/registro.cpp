// SPDX-License-Identifier: GPL-3.0-or-later
// registro.cpp - el registro del sistema para OpenRCT2 en SaguiOS (D671): las marcas que miran las pruebas y los
// errores del juego van a la serie con registrar_texto (userland/inc/sagui.h), sin salir en pantalla.
#include "sagui_orct.h"

#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <ucontext.h>

extern "C" int registrar_texto(const char* t);

namespace SaguiOrct
{
    CiclosFotograma gCiclos;

    void Registro(const char* formato, ...)
    {
        char linha[400];
        int n = snprintf(linha, sizeof linha, "[OPENRCT2] ");
        va_list ap;
        va_start(ap, formato);
        vsnprintf(linha + n, sizeof linha - n, formato, ap);
        va_end(ap);
        registrar_texto(linha);
    }
} // namespace SaguiOrct

// ---- fallos del programa ----
// El kernel solo dice la dirección de una falta de página; para depurar el port, el tratador escribe EIP, la
// dirección y lo alto de la pila (las direcciones de retorno se buscan después con addr2line sobre openrct2.elf).
// Luego vuelve a la acción por defecto y el fallo se repite: el proceso termina como siempre.
namespace
{
    void TratarFalha(int sinal, siginfo_t* info, void* contexto)
    {
        auto* uc = static_cast<ucontext_t*>(contexto);
        const auto* r = uc->uc_mcontext.gregs;
        SaguiOrct::Registro(
            "fallo: sig %d en EIP=%08x dir=%08x ESP=%08x EBP=%08x", sinal, unsigned(r[REG_EIP]),
            unsigned(reinterpret_cast<uintptr_t>(info->si_addr)), unsigned(r[REG_ESP]), unsigned(r[REG_EBP]));
        const auto* pila = reinterpret_cast<const uint32_t*>(r[REG_ESP]);
        for (int l = 0; l < 16; l++)
        {
            const uint32_t* w = pila + l * 8;
            SaguiOrct::Registro(
                "pila %08x: %08x %08x %08x %08x %08x %08x %08x %08x", unsigned(reinterpret_cast<uintptr_t>(w)), w[0], w[1],
                w[2], w[3], w[4], w[5], w[6], w[7]);
        }
        signal(sinal, SIG_DFL);
    }

    struct InstalarTratador
    {
        InstalarTratador()
        {
            struct sigaction a = {};
            a.sa_sigaction = TratarFalha;
            a.sa_flags = SA_SIGINFO;
            sigemptyset(&a.sa_mask);
            sigaction(SIGSEGV, &a, nullptr);
            sigaction(SIGILL, &a, nullptr);
            sigaction(SIGFPE, &a, nullptr);
        }
    } instalarTratador;
} // namespace
