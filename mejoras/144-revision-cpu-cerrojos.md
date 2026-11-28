# 144 - Revisión de la gestión de CPU y de los cerrojos del kernel (8 propuestas)

- **Estado:** aplicadas 1, 3, 5, 6, 7 y 8 (D517, rama `v8.5.8-revision-kernel`); 4 medida y descartada; 2 pendiente
- **Prioridad:** media (dos posibles fallos de equidad y latentes; el resto, rendimiento)
- **Alta:** 2026-11-28
- **Origen:** revisión de solo lectura pedida por el mantenedor (agente Fable, esfuerzo medio, unos 10-15 minutos) sobre la
  rama `v8.5.8-u7411` (commit `36df0065`). No se compiló ni se probó nada: cada propuesta lleva cómo comprobarla.

## Problema / motivación

El mantenedor pidió leer las partes más críticas del kernel (gestión de CPU y cerrojos) y proponer **cambios pequeños** que
solucionen fallos o mejoren el rendimiento, sin cambios de arquitectura (los cerrojos finos ya están previstos para la v10).
Se revisaron el planificador y el cambio de contexto, el SMP maestro/esclavo (D164/D165), el cerrojo general por turnos
(D169), los planificadores seleccionables (D174), la FPU/SSE/AVX por hilo (D178, D381), la paginación en el cambio de contexto
(PAE, D349) y los cerrojos y esperas (spinlocks, futex, `cpu_espera`).

**Conclusión de la revisión:** no hay ningún fallo grave en el diseño D164/D165/D169. Lo marcado como fallo es un problema de
equidad bajo contención (propuesta 1) y dos fallos latentes que hoy no se disparan (6 y 7).

## Informe completo (tal cual lo entregó la revisión)

Rutas relativas a la raíz del repositorio (en la revisión, `/home/alejandro/miniOS/miniOS_master_os_u7411`).

### 1. FALLO (equidad/latencia): el tic de un secundario puede no planificar nunca bajo contención
- **Dónde:** `kernel/nucleo/processos.c:679-695` (`escalonador_tique_secundaria`) y `kernel/nucleo/trava_geral.c:157`
  (`trava_geral_tentar`).
- **Hoy:** con la rebanada agotada, el tic hace un único `trava_geral_tentar()`, que solo entra si el cerrojo está libre y sin
  cola. Si falla, vuelve al programa y reintenta 10 ms después. Con otras CPU haciendo muchas llamadas al sistema, el cerrojo
  está ocupado casi siempre, así que un proceso que solo calcula en un secundario puede pasarse muchos tics de su rebanada.
  Tampoco atiende `planificador_troca_pendente` (prioridad, audio D436, cambio de máscara).
- **Cambio:** contar los intentos fallidos en `cpu_dados_t.extra[0]` (está libre) y, al tercero, esperar el cerrojo de verdad:
  ```c
  if (!planificar) return q;
  if (!trava_geral_tentar()) {
      if (++d->extra[0] < 3) return q;
      trava_geral_pegar();          /* con cola: turno garantizado */
  }
  d->extra[0] = 0;
  return escalonar(q);
  ```
- **Por qué es seguro esperar ahí:** el tic de un secundario solo interrumpe modo usuario, el `hlt` de `espera_sem_trava` (sin
  cerrojo) o kernel que ya lo tiene (`minha`, vuelve al instante). Es la misma situación que la entrada de una llamada al
  sistema.
- **Beneficio:** rebanada acotada a unos 30 ms más la cola, y el audio (D436) y la prioridad no dependen de la suerte.
- **Riesgo:** bajo. Algo más de espera con interrupciones apagadas en ese secundario, como en cualquier llamada.
- **Comprobar:** `tests/h144_planificadores.py`, `tests/h133_smp_multinucleo.py`, `tests/h129_bench_nucleos.py`. Medida:
  `lat_max_us` de `PLAN_INFO` con 3 CPU en un bucle de llamadas y un proceso de cálculo más otro listo fijados a la cuarta,
  antes y después.

### 2. RENDIMIENTO: recarga de CR3 (vaciado de TLB) aunque siga el mismo proceso
- **Dónde:** `kernel/nucleo/processos.c:602-603`.
- **Hoy:** `if (prox->espaco != espaco_atual() || smp_arrancadas()) espaco_ativar(...)`. Con SMP se recarga en cada
  `escalonar()`, también cuando `prox == atual`: fin de rebanada sin nadie más listo, `sis_ceder`, IPI de despertar.
- **Cambio:** `if (prox->espaco != espaco_atual() || (smp_arrancadas() && prox != atual))`.
- **Por qué debería valer:** si el proceso no ha salido de esta CPU, cualquier página que le quite otra CPU pasa por
  `espaco_sincronizar()`, que pone `recarregar_cr3` y se atiende en `depois_de_pegar`. Se repasaron los que llaman
  (`troca.c`, `imagens.c`, `janelas.c`, `bar.c`, `chamadas_processos.c`, `bifurcar.c`, `paginacao.c:698`) y todos los que
  quitan páginas o escritura la llaman.
- **Beneficio:** un vaciado de TLB menos cada 20 ms por proceso de cálculo y por cada `ceder()` sin relevo. Se nota en
  programas con mucha memoria (Doom, navegador, bench).
- **Riesgo:** bajo-medio. Si algún camino quita páginas sin `espaco_sincronizar`, hoy queda tapado por esta recarga.
- **Comprobar:** `tests/h133*`, `tests/h140_hilos.py`, `tests/h141*`, `tests/h146_benchmark.py`, `tests/h129*`, **con KVM**
  (el TCG no modela bien la TLB).

### 3. RENDIMIENTO: cada secundario ocioso toma el cerrojo general 100 veces por segundo
- **Dónde:** `kernel/nucleo/processos.c:688-694`.
- **Hoy:** con `atual->pid == 0`, `planificar` es siempre cierto. Cada tic de cada CPU ociosa hace el CAS sobre `turnos`, el
  bucle de zombis, `planificador_escolher` (64 entradas) y `fpu_trocar`, para casi siempre no encontrar nada. Los despertares
  de verdad ya llegan por IPI (`acordar_ociosa`).
- **Cambio:** antes de intentar el cerrojo, una mirada sin cerrojo y solo de lectura:
  ```c
  if (atual->pid == 0 && !planificador_troca_pendente(cpu)) {
      bool hay = false;
      for (int i = 1; i < MAX_PROCESSOS && !hay; i++)
          hay = tabela[i].estado == P_PRONTO && !tabela[i].na_cpu;
      if (!hay) return q;      /* un falso negativo se corrige en el tic siguiente o por IPI */
  }
  ```
- **Beneficio:** pequeño por CPU, pero crece con el número de núcleos ociosos (hasta 700 tomas por segundo con 8 CPU). Menos
  esperas para las CPU que trabajan.
- **Riesgo:** bajo. La recogida de zombis la sigue haciendo la CPU 0 y quien deja el proceso.
- **Comprobar:** compilar con `VARIANTE_DEFS=-DTRAVA_MEDIR` y comparar `esperas`/`ciclos` por CPU con una CPU cargada y el
  resto ociosas; `tests/h133*`, `tests/h144*`.

### 4. RENDIMIENTO: con SMP, restaurar la FPU al entrar en vez de esperar al #NM
- **Dónde:** `kernel/arch/fpu.c:134-148` (`fpu_trocar`) y `:120-132` (#NM).
- **Hoy:** con SMP el estado ya se guarda siempre al salir (D178), pero la carga sigue perezosa. Cada vez que un proceso que
  usa SSE/AVX vuelve a la CPU, paga una excepción #NM, que entra por `tratar_interrupcao` y toma el cerrojo general, más las
  escrituras de CR0.TS (salidas de VM bajo KVM).
- **Cambio:** en `fpu_trocar`, tras el guardado:
  ```c
  if (smp_arrancadas() && prox->usuario && prox->fpu_usada && dono != prox) {
      clts; carregar(prox->fpu); dono = prox; return;
  }
  ```
  El primer uso sigue por #NM con el estado limpio; con un solo procesador nada cambia.
- **Beneficio:** una excepción y una toma del cerrojo menos por cambio de contexto de cada proceso con FPU (casi todos los
  gráficos y los juegos).
- **Riesgo:** medio. Hay que repasar `fpu_guardar`, las señales y fork, que suponen que `dono == p` equivale a «está en los
  registros»; eso se mantiene. Quien usó la FPU una sola vez paga un XRSTOR de más.
- **Comprobar:** `tests/h40_sse2.py`, `tests/h208*`, `tests/h399_avx2.py`, `tests/h345_bench_x87.py`, `tests/h140*`,
  `tests/h146*` con `--smp` y KVM. Medida: contador de #NM antes y después.

### 5. RENDIMIENTO (trivial): `trocar` se escribe siempre y comparte línea entre CPU
- **Dónde:** `kernel/nucleo/planificadores.c:68-72` (`por_cpu[]`, 12 bytes por CPU, sin alinear) y `:362`
  (`por_cpu[cpu].trocar = 0` en cada `planificador_escolher`).
- **Hoy:** cada `escalonar()` de cualquier CPU ensucia la línea que todas leen en su tic y a la salida de cada llamada
  (`planificador_troca_pendente`, `sistema.c:226`).
- **Cambio:** `if (por_cpu[cpu].trocar) por_cpu[cpu].trocar = 0;` y `__attribute__((aligned(CPU_LINHA_CACHE)))` en la
  estructura, como en `trava_geral.c`.
- **Beneficio:** pequeño; quita un rebote de línea en el camino de salida de las llamadas.
- **Riesgo:** nulo.
- **Comprobar:** `tests/h144*`; `bench 4 s` de la D169.

### 6. FALLO LATENTE: `fatia` es sin signo y se compara con `<= 0`
- **Dónde:** `kernel/inc/cpu_dados.h:49` (`uint32_t fatia`) y `kernel/nucleo/processos.c:667` (`--d->fatia <= 0`).
- **Hoy:** si el tic de la CPU 0 llega con `fatia == 0`, pasa a 0xFFFFFFFF y el proceso no pierde la CPU por rebanada nunca.
  No ocurre porque `escalonar` siempre la repone a 1 o más y la IRQ 0 se queda en la CPU 0 (`ioapic.c:475`). Se rompería si el
  PIT se repartiera a un secundario, donde el tic propio sí deja `fatia == 0` cuando falla el `tentar`, o si
  `planificador_fatia` devolviera 0.
- **Cambio:** `if (d->fatia) d->fatia--;` y comparar con `d->fatia == 0`, como ya hace el tic del secundario.
- **Riesgo:** nulo.
- **Comprobar:** `tests/h144*` y cualquier prueba de arranque.

### 7. FALLO LATENTE y rendimiento: `spin_lock` sin `pause` y `spin_trylock` sin `fundo`
- **Dónde:** `kernel/nucleo/spinlock.c:38-59`, `:61-64` y `:66-76`. Hoy solo lo usa `console_lock` (`console.c:132,153`), por
  eso es latente.
- **Hoy:**
  - El bucle repite `lock cmpxchg` sin `pause` y sin leer antes, así que la línea rebota entre CPU.
  - Tras 1024 intentos (microsegundos) hace `cpu_espera()`, que duerme hasta 10 ms y suelta el cerrojo general, aunque el
    dueño esté en otra CPU y vaya a soltar enseguida.
  - `spin_trylock` no pone `fundo = 1`. Si una IRQ de la misma CPU hace `spin_lock`/`spin_unlock` dentro, `fundo` pasa
    0→1→0 y el cerrojo queda libre con el dueño aún dentro.
- **Cambio:** en la espera, `while (s->estado) pause;` antes del CAS; dormir solo si `!smp_arrancadas()`; en `spin_trylock`,
  `if (cas) { s->fundo = 1; return true; }`.
- **Riesgo:** bajo.
- **Comprobar:** `tests/h126_smp_primitivas.py` y el autotest de `autoteste.c:496`.

### 8. RENDIMIENTO (micro): datos por CPU de la FPU en la misma línea
- **Dónde:** `kernel/arch/fpu.c:62-67`.
- **Hoy:** `dono_cpu[]`, `kernel_nivel_cpu[]` y `kernel_int_cpu[]` son vectores contiguos, y todas las CPU escriben la misma
  línea en cada #NM, cada `fpu_trocar` y cada `fpu_kernel_inicio/fim` (copias SSE de la interfaz gráfica). Además, las macros
  `dono`/`kernel_nivel` llaman a `cpu_atual()` (función no en línea) en cada uso: 4 o 5 veces en el #NM.
- **Cambio:** una estructura `{dono, nivel, ints}` alineada a `CPU_LINHA_CACHE` por CPU y leer `cpu_atual()` una vez por
  función.
- **Riesgo:** nulo; es mecánico.
- **Comprobar:** `tests/h40*`, `tests/h399*`, `tests/h163_wc_smp.py`.

### Revisado y sin nada que proponer
- **Cerrojo por turnos (D169):** espera proporcional con `pause`, modo sin cola bajo hipervisor y reentrada por `minha` son
  correctos.
- **`processo_tirar_da_cpu` / `esperando_trava`:** no hay ventana; la marca se pone antes de esperar y la IPI queda pendiente
  tras el `iret`.
- **`cpu_espera` y `kernel_saida`:** el reconocimiento por `ponto_hlt`/`ponto_depois_hlt` es coherente también cuando el tic
  de un secundario quita la CPU a un proceso dormido en el kernel (D493 lo fija a su CPU).
- **Futex (`hilos.c:148-176`):** comparar y dormir es atómico bajo el cerrojo general.
- **`frequencia_tic_cpu`:** toma el cerrojo en el tic y lo suelta `kernel_saida`; no hay fuga.

**No revisado:** los C-states del gobernador (D106) ni `energia.c` más allá de `frequencia_tic_cpu`.

## Historias de usuario

**HU-144.1 (propuesta 1, fallo de equidad).** Como usuario que tiene un programa de cálculo largo (compilar, IA local, un
juego) en un PC con varios núcleos, quiero que ese programa ceda su turno a tiempo aunque las demás CPU estén haciendo muchas
llamadas al sistema, para que el audio no se corte, las prioridades se respeten y ningún proceso listo espere más de ~30 ms
más la cola del cerrojo.

**HU-144.2 (propuesta 2, TLB).** Como usuario de programas que usan mucha memoria (Doom, el navegador, los bancos de pruebas)
en un PC con SMP, quiero que el sistema no vacíe el TLB cuando el mismo proceso sigue en la misma CPU, para que esos programas
vayan más rápido sin que cambie lo que ven.

**HU-144.3 (propuesta 3, CPU ociosas).** Como usuario de un PC con muchos núcleos (4-8) y poca carga, quiero que los núcleos
sin trabajo no compitan por el cerrojo general cada 10 ms, para que los núcleos que trabajan no esperen por ellos y el sistema
gaste menos.

**HU-144.4 (propuesta 4, FPU).** Como usuario de juegos y programas gráficos (que usan SSE/AVX) en un PC con SMP, quiero que
al volver a la CPU el proceso encuentre ya cargados sus registros de la FPU, para ahorrar una excepción y una toma del cerrojo
general en cada cambio de contexto.

**HU-144.5 (propuestas 5 y 8, líneas de caché).** Como mantenedor, quiero que los datos que escribe cada CPU no compartan
línea de caché con los de las demás, para quitar rebotes de caché en los caminos más usados (salida de cada llamada al
sistema, cambio de FPU) sin cambiar el comportamiento.

**HU-144.6 (propuesta 6, fallo latente).** Como mantenedor, quiero que la rebanada de tiempo (`fatia`) no pueda dar la vuelta
a 0xFFFFFFFF, para que un cambio futuro (repartir el PIT a un secundario, un planificador que devuelva 0) no deje un proceso
con la CPU para siempre.

**HU-144.7 (propuesta 7, fallo latente).** Como mantenedor, quiero que `spin_lock` espere con `pause` leyendo antes de
intentar, que no duerma 10 ms cuando el dueño está en otra CPU y que `spin_trylock` marque su dueño, para que el primer
cerrojo fino que se use (hoy solo `console_lock`) no se quede abierto con una interrupción anidada ni haga rebotar la caché.

## Propuesta de orden de aplicación

1. **Riesgo nulo o bajo, juntas en una rama:** 6, 5, 8, 7, 3 y 1 (en ese orden: de mecánico a lo que cambia el planificador).
   Medir antes y después con `bench 4 s` (D169), `TRAVA_MEDIR` y `PLAN_INFO`.
2. **Aparte, cada una con su rama y pruebas con KVM:** 2 (TLB) y 4 (FPU).
3. Pendiente de otra revisión: los C-states del gobernador (D106) y `energia.c`.

## Criterios de aceptación

- [x] HU-144.1 (D517): latencia máxima 184-274 ms → 37-40 ms en `/testes/planif rr e` (KVM, 4 CPU, `--trava-turnos`).
      Criterio original: `lat_max_us` de `PLAN_INFO` acotado (≈ 30 ms + cola) con 3 CPU en un bucle de llamadas y dos procesos de
      cálculo fijados a la cuarta; h144, h133 y h129 pasan.
- [ ] HU-144.2 **PENDIENTE**: se aplicó (commit `25b20765`) y se midió una vez con KVM sin diferencia apreciable en bench
      (4 s, 4 h, 4); se revirtió (`f25da67b`) sin pasar sus pruebas, por coste de la sesión. Para retomarla: `git revert` del
      revert, pasar las pruebas de abajo con KVM y medir con una carga de mucha memoria (bench apenas la tiene). Criterio: h133, h140, h141, h146 y h129 pasan con KVM; medida de bench sin regresión y con mejora en los de memoria.
- [x] HU-144.3 (D517): con `-DTRAVA_MEDIR`, las CPU ociosas pasan de ~900-1400 mil ciclos con el cerrojo en 8 s a 0.
      Criterio original: con `-DTRAVA_MEDIR`, menos `esperas`/`ciclos` en las CPU ociosas; h133 y h144 pasan.
- [ ] HU-144.4 **DESCARTADA** (D517): el contador de #NM baja (172 → 11 en `benchmark --rapido`, 189-394 → 6 en
      `ymm 3 4`) pero a cambio hay 387-913 cargas del estado y la nota no cambia; revertida (`9d997fae` y su revert `69354a3a`; se midió con la propuesta 2 también aplicada, antes y después). Queda
      el diagnóstico `-DFPU_MEDIR`. Criterio original: contador de #NM menor tras el cambio; h40, h208, h399, h345, h140 y h146 pasan con `--smp` y KVM.
- [x] HU-144.5 (D517): h144, h40, h399 y h163 pasan; `bench 4 s` sin regresión.
- [x] HU-144.6 (D517): h144 y una prueba de arranque pasan; no hay comparación `<= 0` sobre un sin signo en el planificador.
- [x] HU-144.7 (D517; la prueba nueva es la autoprueba `smp` del kernel, que h126 comprueba): h126 y el autotest de `autoteste.c` pasan; prueba nueva (unidad) de `spin_trylock` con anidamiento.
- [x] Decisión registrada en `docs/decisoes.md` al aplicarlas: D517.

## Estado al parar la sesión (2026-11-28, PARA del mantenedor)

- En la rama quedan aplicadas 1, 3, 5, 6, 7 y 8, más la parte «e» de `/testes/planif` y el diagnóstico `-DFPU_MEDIR`.
  Las propuestas 2 y 4 están en el historial aplicadas y revertidas: el código final no las lleva.
- **Probado con KVM** (h126, h133, h144, h129, h40, h399, h163, h140, h05) el estado del commit de la propuesta 1
  (`4f567404`). El commit posterior del diagnóstico `FPU_MEDIR` añade un contador de #NM a `fpu.c`; compiló, pero la
  batería **no se repitió** sobre el estado final (se paró al empezar). h09 falla por memoria (espera 512 MB y la
  máquina de prueba tenía 2 GB): no se comprobó si falla igual sin estos cambios.
- **`build/` de esta copia no corresponde al código final**: la última compilación llevaba las propuestas 2 y 4.
  Hay que recompilar antes de probar.
- Pendiente: repetir las pruebas sobre el estado final; propuesta 2 (ver HU-144.2).

## Notas

- La revisión fue solo de lectura; los números de línea son de `36df0065` (`v8.5.8-u7411`) y pueden moverse.
- Relacionado: D164/D165 (SMP maestro/esclavo), D169 (cerrojo por turnos), D174 (planificadores), D178 (FPU con SMP),
  D349 (PAE), D381 (AVX/XSAVE), D436 (audio), D493 (vigía y procesos fijados a su CPU). Cerrojos finos: v10.
