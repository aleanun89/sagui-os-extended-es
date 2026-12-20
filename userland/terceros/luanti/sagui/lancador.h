// SPDX-License-Identifier: GPL-3.0-or-later
// lancador.h - lo que el resto de Luanti usa del lanzador de SaguiOS (D675).
#pragma once
extern double sagui_arranque;   // segundos del reloj monótono al entrar en principal()
// Una vez por cuadro dentro del mundo: cada 5 s deja una línea «MEDIDA fps ...» en el registro del sistema.
void sagui_medida(unsigned long long desenho_us, float alcance, float x, float y, float z, float giro, float inclinacao);
// Pone los cerrojos de pthread en SQLite (antes de abrir ninguna base).
bool sagui_sqlite_hilos();
