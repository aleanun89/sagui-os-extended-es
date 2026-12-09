// SPDX-License-Identifier: GPL-3.0-only
/* autoteste.c - pruebas que el kernel ejecuta sobre sí mismo.
 *
 * La imagen normal nunca ejecuta nada de aquí. Las pruebas automáticas (tests/)
 * generan una imagen con el nombre de una prueba grabado en el encabezado de boot
 * (tools/mkimagem.py --teste NOME); el kernel lo recibe en la boot_info y llama a
 * autoteste_executar(). El resultado va a la serial, que la prueba lee:
 * "[TESTE] <nome> ok" o "[TESTE] <nome> FALHOU: motivo". */
#include "autoteste.h"
#include "atomicas.h"
#include "spinlock.h"
#include "cpu_dados.h"
#include "bootinfo.h"
#include "console.h"
#include "cpu.h"
#include "relogio.h"
#include "texto.h"
#include "teclado.h"
#include "sgfs.h"
#include "caminho.h"
#include "paginacao.h"
#include "processo.h"
#include "trava.h"
#include "abi.h"
#include "vfs.h"
#include "video.h"
#include "disco.h"
#include "memoria.h"
#include "memalta.h"
#include "troca.h"
#include "compressor.h"

static int falhas;

static void confere(bool cond, const char *o_que)
{
    if (!cond) {
        falhas++;
        klog("[TESTE] falha: %s\n", o_que);
    }
}

/* H05: el kernel provoca una división por cero; la pantalla de error tiene que aparecer. */
static void teste_divisao(void)
{
    kprintf("Autoprueba: voy a dividir por cero a propósito...\n");
    volatile int zero = 0;
    volatile int r = 10 / zero;
    (void)r;
    klog("[TESTE] divisao FALHOU: a CPU nao gerou a excecao\n");
}

/* H05: el contador de tiempo avanza, y a la velocidad correcta (comparado con el CMOS). */
static void teste_relogio(void)
{
    uint32_t t0 = relogio_tiques();
    data_hora_t d0, d1;
    cmos_ler_data(&d0);
    for (int i = 1; i <= 3; i++) {
        relogio_dormir_ms(1000);
        klog("[TESTE] segundos desde o boot: %u (tiques %u)\n", relogio_segundos(), relogio_tiques());
    }
    cmos_ler_data(&d1);
    uint32_t dt = relogio_tiques() - t0;
    confere(dt >= 300 && dt <= 310, "3 segundos devem dar ~300 tiques");
    int s0 = d0.minuto * 60 + d0.segundo, s1 = d1.minuto * 60 + d1.segundo;
    int passou = (s1 - s0 + 3600) % 3600;
    klog("[TESTE] CMOS andou %d s enquanto o PIT contou %u tiques\n", passou, dt);
    confere(passou >= 2 && passou <= 4, "o relógio CMOS deve andar ~3 s");
}

/* Generador pseudoaleatorio simple (congruencial lineal), sólo para variar los
 * tamaños de la prueba de forma reproducible. */
static uint32_t semente = 12345;
static uint32_t aleatorio(void)
{
    semente = semente * 1103515245u + 12345u;
    return semente >> 8;
}

#define BLOCOS 300

static uint8_t padrao(uint32_t bloco, uint32_t i) { return (uint8_t)(bloco * 31 + i * 7 + 1); }

static void preencher(uint8_t *p, uint32_t tam, uint32_t id)
{
    for (uint32_t i = 0; i < tam; i++) p[i] = padrao(id, i);
}

static bool intacto(const uint8_t *p, uint32_t tam, uint32_t id)
{
    for (uint32_t i = 0; i < tam; i++)
        if (p[i] != padrao(id, i)) return false;
    return true;
}

/* H06: páginas físicas y kmalloc/kfree. */
static void teste_memoria(void)
{
    extern char _kernel_inicio[], _kernel_fim[];
    static uint32_t paginas[1000];
    static uint8_t *ptr[BLOCOS];
    static uint32_t tam[BLOCOS], id[BLOCOS];
    estat_memoria_t e0, e1;
    memoria_estatisticas(&e0);
    klog("[TESTE] livres no inicio: %u paginas\n", e0.paginas_livres);

    /* 1. Páginas sueltas: alineadas, distintas, fuera del kernel y del 1er MB. */
    bool ok = true;
    for (int i = 0; i < 1000; i++) {
        paginas[i] = memfisica_alocar();
        uint32_t p = paginas[i];
        if (!p || (p & 0xFFF) || p < 0x100000 || p >= MEMFIS_LIMITE ||
            (p >= (uint32_t)_kernel_inicio && p < (uint32_t)_kernel_fim) ||
            (p >= info_boot.ramdisk_inicio && p < info_boot.ramdisk_inicio + info_boot.ramdisk_bytes))
            ok = false;
        *(volatile uint32_t *)p = 0xCAFE0000u + i;   /* la página tiene que ser RAM de verdad */
    }
    for (int i = 0; i < 1000; i++)
        if (*(volatile uint32_t *)paginas[i] != 0xCAFE0000u + i) ok = false;
    confere(ok, "1000 páginas válidas, distintas e graváveis");
    for (int i = 0; i < 1000; i++) memfisica_liberar(paginas[i]);
    /* D348: paginas_livres cuenta baja + alta. */
    confere(memfisica_livres() + memfisica_livres_alta() == e0.paginas_livres, "páginas avulsas voltam ao bitmap");

    uint32_t seq = memfisica_alocar_seguidas(16);
    confere(seq != 0 && (seq & 0xFFF) == 0, "16 páginas seguidas");
    memset((void *)seq, 0x5A, 16 * PAGINA);
    memfisica_liberar_seguidas(seq, 16);

    /* 2. kmalloc con tamaños variados (pequeños y grandes). */
    for (uint32_t i = 0; i < BLOCOS; i++) {
        uint32_t r = aleatorio();
        tam[i] = (r & 3) == 0 ? 2100 + r % 40000 : 1 + r % 2040;
        ptr[i] = kmalloc(tam[i]);
        id[i] = i;
        confere(ptr[i] != NULL, "kmalloc devolveu memória");
        if (!ptr[i]) return;
        confere(((uint32_t)ptr[i] & 7) == 0, "ponteiro alinhado em 8 bytes");
        preencher(ptr[i], tam[i], id[i]);
    }
    /* Ningún bloque puede superponerse con otro. */
    ok = true;
    for (uint32_t i = 0; i < BLOCOS; i++)
        for (uint32_t j = i + 1; j < BLOCOS; j++)
            if ((uint32_t)ptr[i] < (uint32_t)ptr[j] + tam[j] && (uint32_t)ptr[j] < (uint32_t)ptr[i] + tam[i])
                ok = false;
    confere(ok, "nenhum bloco se sobrepõe a outro");

    /* Libera la mitad, asigna de nuevo encima de los huecos, comprueba todo. */
    for (uint32_t i = 0; i < BLOCOS; i += 2) kfree(ptr[i]);
    for (uint32_t i = 0; i < BLOCOS; i += 2) {
        uint32_t r = aleatorio();
        tam[i] = (r & 7) == 0 ? 3000 + r % 20000 : 1 + r % 1500;
        id[i] = 1000 + i;
        ptr[i] = kmalloc(tam[i]);
        if (!ptr[i]) { confere(false, "realocação"); return; }
        preencher(ptr[i], tam[i], id[i]);
    }
    ok = true;
    for (uint32_t i = 0; i < BLOCOS; i++)
        if (!intacto(ptr[i], tam[i], id[i])) ok = false;
    confere(ok, "todos os blocos mantêm o conteúdo depois de liberar e realocar");

    /* Liberar dos veces se detecta y no estropea nada. */
    uint8_t *x = kmalloc(40);
    kfree(x);
    kfree(x);
    uint8_t *y = kmalloc(40), *z = kmalloc(40);
    confere(y != z, "liberação dupla não faz o mesmo bloco ser entregue duas vezes");
    kfree(y); kfree(z);

    for (uint32_t i = 0; i < BLOCOS; i++) kfree(ptr[i]);
    memoria_estatisticas(&e1);
    klog("[TESTE] livres no fim: %u paginas; paginas nas classes: %u -> %u; blocos em uso %u; grandes %u\n",
         e1.paginas_livres, e0.heap_paginas, e1.heap_paginas, e1.heap_blocos_usados, e1.heap_grandes);
    confere(e1.heap_blocos_usados == e0.heap_blocos_usados && e1.heap_grandes == e0.heap_grandes,
            "nenhum bloco ficou marcado como em uso");
    confere(e1.paginas_livres + (e1.heap_paginas - e0.heap_paginas) == e0.paginas_livres,
            "páginas grandes voltaram ao bitmap (só as das classes pequenas ficam com o heap)");
    kprintf("Autoprueba de memoria: %u bloques de 1 B a 42 KB reservados, comprobados y liberados.\n", BLOCOS * 3 / 2);
}

/* H07: repite lo que se escriba hasta el Enter y registra los códigos en la serial,
 * para que la prueba compare con lo que debería salir del mapa del layout. */
static void ecoar_teclado(void)
{
    char hex[400];
    int n = 0;
    kprintf("Autoprueba del teclado: escribe y pulsa Intro.\n> ");
    klog("[TESTE] teclado pronto\n");
    for (;;) {
        int t = teclado_ler();
        if (t == '\n') break;
        klog("[TECLA] %x\n", t);
        if (t >= 0x20 && t < 0x100 && t != 0x7F) kprintf("%c", t);
        else if (t < 0x20) kprintf("^%c", t + '@');
        if (n < (int)sizeof hex - 5) n += snformatar(hex + n, sizeof hex - n, "%02x", t & 0xFF);
    }
    kprintf("\n");
    klog("[TESTE] teclado linha=%s\n", hex);
}

static void teste_teclado(void)    { teclado_layout(TECLADO_ABNT2); ecoar_teclado(); }
static void teste_teclado_es(void) { teclado_layout(TECLADO_ES); ecoar_teclado(); }
/* D645: el resto de distribuciones (h645). */
static void teste_teclado_la(void)     { teclado_layout(TECLADO_LA); ecoar_teclado(); }
static void teste_teclado_pt(void)     { teclado_layout(TECLADO_PT); ecoar_teclado(); }
static void teste_teclado_us(void)     { teclado_layout(TECLADO_US); ecoar_teclado(); }
static void teste_teclado_usintl(void) { teclado_layout(TECLADO_USINTL); ecoar_teclado(); }
static void teste_teclado_uk(void)     { teclado_layout(TECLADO_UK); ecoar_teclado(); }
static void teste_teclado_fr(void)     { teclado_layout(TECLADO_FR); ecoar_teclado(); }
static void teste_teclado_de(void)     { teclado_layout(TECLADO_DE); ecoar_teclado(); }
static void teste_teclado_it(void)     { teclado_layout(TECLADO_IT); ecoar_teclado(); }

/* H08: lista todas las entradas y lee el leia-me.txt entero, en trozos. */
static void listar_sgfs(const char *pasta, int nivel)
{
    uint32_t pos = 0;
    const sgfs_entrada_t *e;
    while ((e = sgfs_proximo_filho(pasta, &pos))) {
        static const char *tipos[] = { "?", "arquivo", "pasta", "programa" };
        klog("[SGFS] %-8s %6u /%s\n", tipos[e->tipo <= 3 ? e->tipo : 0], e->tamanho, e->caminho);
        kprintf("%*s%s%s\n", nivel * 2 + 2, "", sgfs_nome(e), e->tipo == SGFS_PASTA ? "/" : "");
        if (e->tipo == SGFS_PASTA)
            listar_sgfs(e->caminho, nivel + 1);
    }
}

static bool caminho_da(const char *atual, const char *alvo, const char *esperado)
{
    char saida[CAMINHO_MAX];
    bool ok = caminho_resolver(atual, alvo, saida, sizeof saida) && txt_compara(saida, esperado) == 0;
    if (!ok) klog("[TESTE] caminho %s + %s deu %s (esperado %s)\n", atual, alvo, saida, esperado);
    return ok;
}

static void teste_sgfs(void)
{
    kprintf("Contenido del ramdisk:\n");
    listar_sgfs("/", 0);
    uint32_t n = 0;
    for (uint32_t i = 0; i < sgfs_quantidade(); i++) n++;
    klog("[SGFS] total %u entradas\n", n);

    const sgfs_entrada_t *e = sgfs_procurar("/leia-me.txt");
    confere(e && e->tipo == SGFS_ARQUIVO, "leia-me.txt existe e é arquivo");
    if (!e) return;
    char *buf = kmalloc(e->tamanho + 1);
    uint32_t lidos = 0, r;
    while ((r = sgfs_ler(e, lidos, buf + lidos, 100)) > 0)   /* trozos de 100: prueba el desplazamiento */
        lidos += r;
    confere(lidos == e->tamanho, "leu o arquivo inteiro");
    klog("[ARQ-INICIO]\n");
    for (uint32_t i = 0; i < lidos; i++) serial_char(buf[i]);
    klog("[ARQ-FIM]\n");
    kfree(buf);

    confere(sgfs_procurar("/nao-existe.txt") == NULL, "arquivo inexistente não é encontrado");
    confere(sgfs_procurar("/historia") && sgfs_procurar("historia")->tipo == SGFS_PASTA, "historia é pasta");
    confere(sgfs_procurar("/")->tipo == SGFS_PASTA, "a raiz é pasta");
    char lixo[4];
    confere(sgfs_ler(sgfs_procurar("/historia"), 0, lixo, 4) == 0, "ler uma pasta não devolve dados");
    confere(sgfs_ler(e, e->tamanho, lixo, 4) == 0, "ler depois do fim devolve 0");
    confere(caminho_da("/historia", "../arte/./sagui.txt", "/arte/sagui.txt"), "caminho com .. e .");
    confere(caminho_da("/", "..", "/"), ".. na raiz continua na raiz");
    confere(caminho_da("/a/b", "/c//d/", "/c/d"), "caminho absoluto com barras repetidas");
    confere(caminho_da("/a", "b/../../..", "/"), "vários .. seguidos");
}

/* H10: dos espacios de direcciones, misma dirección virtual, valores distintos. */
static uint32_t valor_global = 0x5A6E1234;

static void teste_paginacao(void)
{
    uint32_t livres0 = memfisica_livres() + memfisica_livres_alta();   /* D348: las dos zonas */
    espaco_t e1 = espaco_criar(), e2 = espaco_criar();
    confere(e1 && e2 && e1 != e2, "dois diretórios criados");
    const uint32_t v = USUARIO_INICIO;
    confere(espaco_alocar(e1, v, PAGINA, PG_ESCRITA | PG_USUARIO), "página no espaço 1");
    confere(espaco_alocar(e2, v, PAGINA, PG_ESCRITA | PG_USUARIO), "página no espaço 2");
    confere(espaco_traduzir(espaco_kernel(), v, NULL) == 0, "o espaço do kernel não vê a área dos programas");

    espaco_ativar(e1);
    *(volatile uint32_t *)v = 0x11111111;
    confere(valor_global == 0x5A6E1234, "o kernel continua visível dentro do espaço 1");
    espaco_ativar(e2);
    *(volatile uint32_t *)v = 0x22222222;
    espaco_ativar(e1);
    uint32_t lido1 = *(volatile uint32_t *)v;
    espaco_ativar(e2);
    uint32_t lido2 = *(volatile uint32_t *)v;
    espaco_ativar(espaco_kernel());
    fis_t f1 = espaco_traduzir(e1, v, NULL), f2 = espaco_traduzir(e2, v, NULL);
    klog("[TESTE] endereco virtual %x: espaco 1 = %x (fisico %x%08x), espaco 2 = %x (fisico %x%08x)\n",
         v, lido1, (uint32_t)(f1 >> 32), (uint32_t)f1, lido2, (uint32_t)(f2 >> 32), (uint32_t)f2);
    kprintf("Misma dirección 0x%08x: el espacio 1 lee 0x%08x, el espacio 2 lee 0x%08x\n", v, lido1, lido2);
    confere(lido1 == 0x11111111 && lido2 == 0x22222222, "cada espaço lê o próprio valor");
    confere(espaco_traduzir(e1, v, NULL) != espaco_traduzir(e2, v, NULL), "páginas físicas diferentes");

    espaco_destruir(e1);
    espaco_destruir(e2);
    confere(memfisica_livres() + memfisica_livres_alta() == livres0, "destruir os espaços devolve todas as páginas");
}

/* H10: el acceso a una dirección no mapeada tiene que generar la pantalla de falta de página. */
static void teste_falta_pagina(void)
{
    kprintf("Autoprueba: voy a leer la dirección 0x90000000, que no está asignada...\n");
    volatile uint32_t x = *(volatile uint32_t *)0x90000000;
    (void)x;
    klog("[TESTE] falta_pagina FALHOU: a leitura passou\n");
}

/* H11: dos tareas que sólo escriben, sin nunca ceder el turno. Si la salida
 * alterna entre A y B, quien alternó fue el planificador, en el tic del reloj. */
static volatile int tarefas_vivas;

static void tarefa_letra(void *arg)
{
    char letra = (char)(uint32_t)arg;
    for (int i = 0; i < 60; i++) {
        serial_char(letra);
        console_char(letra);
        /* Espera activa hasta el próximo tic: gasta CPU sin llamar al planificador. */
        uint32_t t = relogio_tiques();
        while (relogio_tiques() == t)
            ;
    }
    tarefas_vivas--;
}

static void teste_tarefas(void)
{
    kprintf("Dos tareas imprimiendo A y B, sin cooperar:\n");
    tarefas_vivas = 2;
    klog("[TESTE] saida=");
    processo_t *a = tarefa_kernel("tarefa-A", tarefa_letra, (void *)'A');
    processo_t *b = tarefa_kernel("tarefa-B", tarefa_letra, (void *)'B');
    confere(a && b && a->pid != b->pid, "duas tarefas com PIDs diferentes");
    while (tarefas_vivas > 0)
        cpu_espera();   /* este es el proceso 0: sólo corre cuando A y B no están listos */
    klog("\n");
    kprintf("\n");
    relogio_dormir_ms(100);
    confere(processo_por_pid(a->pid) == NULL && processo_por_pid(b->pid) == NULL,
            "tarefas terminadas foram recolhidas");
}

/* H12: programas en el anillo 3. */
extern const uint8_t anel3_ola[], anel3_ola_fim[], anel3_cli[], anel3_cli_fim[],
                     anel3_espiao[], anel3_espiao_fim[];

static processo_t *rodar_no_anel3(const char *nome, const uint8_t *ini, const uint8_t *fim)
{
    processo_t *p = processo_novo(nome, -1);   /* padre -1: este autoteste lo recoge */
    if (!p) return NULL;
    p->espaco = espaco_criar();
    espaco_alocar(p->espaco, USUARIO_INICIO, PAGINA, PG_USUARIO | PG_ESCRITA);
    espaco_alocar(p->espaco, USUARIO_FIM - PAGINA, PAGINA, PG_USUARIO | PG_ESCRITA);
    /* La página puede ser alta (D348): se escribe por una ventana temporal. */
    fisica_escrever(espaco_traduzir(p->espaco, USUARIO_INICIO, NULL), ini, (uint32_t)(fim - ini));
    arquivos_herdar(p, NULL);   /* terminal como entrada 0 y salidas 1 y 2 */
    processo_preparar_usuario(p, USUARIO_INICIO, USUARIO_FIM);
    return p;
}

static int esperar_zumbi(processo_t *p)
{
    while (p->estado != P_ZUMBI || p->na_cpu)   /* D165: que ninguna CPU lo tenga */
        cpu_espera();
    int c = p->codigo_saida;
    klog("[TESTE] %s terminou: codigo %d, motivo '%s'\n", p->nome, c, p->motivo);
    processo_liberar(p);
    return c;
}

static void teste_anel3(void)
{
    estat_memoria_t m0, m1;
    memoria_estatisticas(&m0);
    processo_t *a = rodar_no_anel3("ola-anel3", anel3_ola, anel3_ola_fim);
    confere(a != NULL, "processo criado");
    if (!a) return;
    int c = esperar_zumbi(a);
    confere(c == 42, "escrever funcionou e recusou o ponteiro para o kernel (saída 42)");

    processo_t *b = rodar_no_anel3("cli-anel3", anel3_cli, anel3_cli_fim);
    c = esperar_zumbi(b);
    confere(c == SAIDA_ENCERRADO_PELO_KERNEL, "cli no anel 3 encerrou só aquele processo");

    processo_t *d = rodar_no_anel3("espiao-anel3", anel3_espiao, anel3_espiao_fim);
    c = esperar_zumbi(d);
    confere(c == SAIDA_ENCERRADO_PELO_KERNEL, "ler a memória do kernel encerrou o processo");

    /* Las páginas que kmalloc tomó para bloques pequeños quedan con él (D008). */
    memoria_estatisticas(&m1);
    confere(m1.paginas_livres + (m1.heap_paginas - m0.heap_paginas) == m0.paginas_livres,
            "a memória dos três processos foi toda devolvida");
    kprintf("El kernel sigue en pie después de los dos programas con error.\n");
}

/* H17: fondo de color y formas en la resolución detectada. */
static void teste_grafico(void)
{
    confere(video_ativo() || video_iniciar(), "modo gráfico ligado pelo estágio 2");
    if (!video_ativo()) return;
    int l = (int)video_largura(), a = (int)video_altura();
    klog("[TESTE] video %dx%d\n", l, a);
    video_degrade_vertical(0, 0, l, a, RGB(0, 120, 60), RGB(10, 40, 120));   /* verde a azul */
    video_retangulo(40, 40, 200, 120, RGB(255, 210, 0));                     /* amarillo lleno */
    video_caixa(280, 40, 200, 120, RGB(255, 255, 255), RGB(200, 0, 0));      /* blanco con borde rojo */
    video_moldura(520, 40, 200, 120, 6, RGB(0, 0, 0));                        /* sólo el borde, grueso */
    for (int i = 0; i <= 10; i++)                                              /* abanico de líneas */
        video_linha(40, a - 40, 40 + i * (l / 2 - 40) / 10, a / 2, RGB(255, 255, 255));
    video_linha(l / 2, a / 2, l - 40, a - 40, RGB(255, 80, 80));
    video_linha(l - 40, a / 2, l / 2, a - 40, RGB(80, 255, 80));
    for (int i = 0; i < 8; i++)                                                /* barras de color */
        video_retangulo(l / 2 + 20 + i * 30, 200, 26, 80, RGB((i & 1) * 255, ((i >> 1) & 1) * 255, ((i >> 2) & 1) * 255));
    video_mostrar_tudo();
}

/* H19-fix: simula en QEMU lo que pasó en el G470: la interrupción del ratón
 * no llega. Los bytes del ratón quedan en la cola del controlador; el sistema tiene
 * que seguir con el teclado funcionando (y el ratón moviéndose por el reloj). */
static void teste_sem_irq12(void)
{
    irq_desabilitar(12);
    kprintf("Autoprueba: IRQ 12 (ratón) bloqueada a propósito.\n");
}

/* H31: lee y graba sectores del pendrive por el Bulk-Only/SCSI. La VPS comprueba
 * el archivo de la imagen después, byte a byte. */
static void teste_usb_setores(void)
{
    disco_t *d = disco_por_nome("usb0");   /* el disco 0 puede ser el IDE de arranque (D040) */
    confere(d != NULL, "um pendrive foi reconhecido");
    if (!d) return;
    uint8_t *buf = kmalloc(64 * 512), *volta = kmalloc(64 * 512);
    /* Lectura: los 64 primeros sectores; la suma va a la serial. */
    confere(d->ler(d, 0, 64, buf) == 0, "leitura de 64 setores");
    uint32_t soma = 0;
    for (int i = 0; i < 64 * 512; i++) soma = soma * 31 + buf[i];
    klog("[TESTE] soma setores 0-63: %x\n", soma);
    /* Grabación: un patrón en 40 sectores a partir del 100000 (área libre del FAT32). */
    for (int i = 0; i < 40 * 512; i++) buf[i] = (uint8_t)(i * 7 + i / 512);
    confere(d->escrever(d, 100000, 40, buf) == 0, "gravação de 40 setores");
    memset(volta, 0, 40 * 512);
    confere(d->ler(d, 100000, 40, volta) == 0, "releitura");
    confere(memcmp(buf, volta, 40 * 512) == 0, "o que foi lido é igual ao que foi gravado");
    /* Un solo sector, al final del disco. */
    memset(buf, 0xA5, 512);
    confere(d->escrever(d, d->setores - 1, 1, buf) == 0, "gravação do último setor");
    kfree(buf); kfree(volta);
}

typedef struct {
    const char *nome;
    void (*funcao)(void);
} autoteste_t;

/* H126: las primitivas del SMP (D150). Con un solo procesador no se puede
 * probar que dos núcleos compitan por el mismo dato, pero sí que las
 * primitivas atómicas, el cerrojo de espera activa y los datos por CPU hacen
 * lo que tienen que hacer. */
static void teste_smp(void)
{
    /* ---- las atómicas de 32 bits ---- */
    volatile uint32_t v = 5;
    /* Cada comprobación va justo detrás da sua operación: o valor de "v" que
     * se compara é o que ficou logo depois da operación, non o de depois de
     * todas (que era o erro da primeira vez). */
    int cas = atomic_cas32(&v, 5, 7);
    confere(cas == 1 && v == 7, "a comparação e troca muda o valor quando o esperado bate certo");
    int falhou = atomic_cas32(&v, 5, 9);
    confere(falhou == 0 && v == 7, "a comparação e troca não muda nada quando o esperado está errado");
    uint32_t add = atomic_add32(&v, 3);
    confere(add == 7 && v == 10, "a soma devolve o valor anterior");
    uint32_t sub = atomic_sub32(&v, 4);
    confere(sub == 10 && v == 6, "a subtração devolve o valor anterior");
    uint32_t inc = atomic_inc32(&v);
    confere(inc == 6 && v == 7, "o incremento devolve o valor anterior");
    uint32_t dec = atomic_dec32(&v);
    confere(dec == 7 && v == 6, "o decremento devolve o valor anterior");
    atomic_barrier();
    klog("[TESTE] atomicas: cas=%d falhou=%d add=%u sub=%u inc=%u dec=%u final=%u\n",
         cas, falhou, add, sub, inc, dec, v);

    /* ---- las de 64 bits (sólo si la CPU tiene cmpxchg8b) ---- */
    static volatile uint64_t w64 ALINHADO(8);
    int tem64 = atomicas_tem_cas64() ? 1 : 0;
    int cas64 = 0;
    uint64_t add64 = 0;
    if (tem64) {
        w64 = 100;
        add64 = atomic_add64(&w64, 5);
        confere(add64 == 100 && w64 == 105, "a soma de 64 bits devolve o valor anterior");
        cas64 = atomic_cas64(&w64, 105, 200) ? 1 : 0;
        confere(cas64 == 1 && w64 == 200, "a comparação e troca de 64 bits");
    }
    klog("[TESTE] atomicas64: tem=%d add=%u cas=%d final=%u\n",
         tem64, (unsigned)add64, cas64, (unsigned)w64);

    /* ---- el cerrojo de espera activa ---- */
    spinlock_t s = SPINLOCK_INICIAL("teste-smp");
    int primeiro = spin_trylock(&s) ? 1 : 0;
    int segundo = spin_trylock(&s) ? 1 : 0;   /* ya está tomado: no puede */
    spin_unlock(&s);
    int terceiro = spin_trylock(&s) ? 1 : 0;  /* libre otra vez */
    spin_unlock(&s);
    spin_lock(&s);          /* la espera normal: el cerrojo está libre */
    spin_unlock(&s);
    confere(primeiro == 1 && segundo == 0 && terceiro == 1, "o cerrojo de espera ativa se toma y se suelta");
    klog("[TESTE] spinlock: primeiro=%d segundo=%d terceiro=%d\n", primeiro, segundo, terceiro);
    /* D517: el anidamiento sobre un spin_trylock (lo que hace una interrupción de esta CPU que
     * toma y suelta el mismo cerrojo): al salir el de dentro, el de fuera sigue tomado. */
    int fora = spin_trylock(&s) ? 1 : 0;
    spin_lock(&s);          /* ya es de esta CPU: entra sin esperar (un escalón más) */
    spin_unlock(&s);
    int ainda = s.estado != 0 ? 1 : 0;        /* el de fuera no se soltó */
    int outro = spin_trylock(&s) ? 1 : 0;     /* tomado: no puede */
    spin_unlock(&s);
    int livre = s.estado == 0 ? 1 : 0;
    confere(fora == 1 && ainda == 1 && outro == 0 && livre == 1, "spin_trylock aguanta un spin_lock anidado");
    klog("[TESTE] spinlock anidado: fora=%d ainda=%d outro=%d livre=%d\n", fora, ainda, outro, livre);

    /* ---- los datos por CPU ---- */
    cpu_dados_t *d = cpu_dados(0);
    confere(cpu_atual() == 0, "a CPU atual é a 0 (só há um processador)");
    confere(d != NULL, "os dados da CPU 0 existem");
    confere(d && ((uintptr_t)d & (CPU_LINHA_CACHE - 1)) == 0, "os dados por CPU estão alinhados a 64 bytes");
    confere(cpu_dados(CPU_MAX) == NULL, "uma CPU que não existe não tem dados");
    confere(cpu_numero() >= 1, "a máquina diz ter pelo menos um processador");
    klog("[TESTE] cpu: atual=%u numero=%u pilha=%u\n", cpu_atual(), cpu_numero(),
         cpu_pilha(0) ? CPU_PILHA_KERNEL : 0);
}

/* D352: la swap comprimida. El compresor con varios tipos de página, y un espacio con
 * páginas de patrones que se sacan a la swap, se traen (espaco_traduzir) y se comparan; al
 * destruirlo vuelve toda la memoria, almacén incluido. */
static uint32_t semente_troca = 7;
static uint32_t aleatorio_troca(void) { semente_troca = semente_troca * 1103515245u + 12345u; return semente_troca >> 8; }

static void pagina_padrao(uint8_t *p, uint32_t i)
{
    for (uint32_t k = 0; k < PAGINA; k++) {
        switch (i % 5) {
        case 0: p[k] = (uint8_t)(k / 16 + i); break;                         /* comprime bien */
        case 1: p[k] = 0; break;                                             /* a cero */
        case 2: p[k] = (uint8_t)aleatorio_troca(); break;                   /* no comprime */
        case 3: p[k] = (k & 7) ? (uint8_t)i : (uint8_t)aleatorio_troca(); break;   /* a medias */
        default: p[k] = "texto de prueba de la swap, "[k % 28]; break;
        }
    }
}

static void teste_troca(void)
{
    static uint8_t a[PAGINA], c[PAGINA], d[PAGINA];
    uint32_t ok = 0;
    for (uint32_t i = 0; i < 50; i++) {
        pagina_padrao(a, i);
        uint32_t n = comp_pagina(a, c, 3068);
        if (i % 5 == 2) { confere(n == 0, "uma página aleatória não comprime"); continue; }
        confere(n > 0, "a página comprime");
        if (n && descomp_pagina(c, n, d) && memcmp(a, d, PAGINA) == 0) ok++;
        if (n) { c[n / 2] ^= 0x55; descomp_pagina(c, n, d); }   /* corrupto: no debe salirse */
    }
    confere(ok == 40, "comprimir e descomprimir devolve o mesmo");
    klog("[TESTE] troca: compresor %u/40 paginas iguais\n", ok);
    if (!troca_ativa()) { klog("[TESTE] troca: swap desativada, so o compressor\n"); return; }

    const uint32_t N = 64, v0 = USUARIO_INICIO;
    uint32_t livres0 = memfisica_livres() + memfisica_livres_alta();
    espaco_t e = espaco_criar();
    confere(e != 0, "espaço criado");
    confere(espaco_alocar(e, v0, N * PAGINA, PG_USUARIO | PG_ESCRITA | PG_NX), "64 páginas");
    semente_troca = 7;
    for (uint32_t i = 0; i < N; i++) {
        pagina_padrao(a, i);
        fisica_escrever(espaco_traduzir(e, v0 + i * PAGINA, NULL), a, PAGINA);
    }
    for (uint32_t volta = 0; volta < 3; volta++) {
        uint32_t fora = troca_sacar_faixa(e, v0, v0 + N * PAGINA);
        uint32_t na_troca = espaco_paginas_troca(e);
        klog("[TESTE] troca: volta %u: %u paginas na swap (%u presentes)\n", volta, na_troca, espaco_paginas_usuario(e));
        confere(fora == N - N / 5 - 1 && na_troca == fora, "todas menos as aleatórias vão para a swap");
        semente_troca = 7;
        uint32_t iguais = 0;
        for (uint32_t i = 0; i < N; i++) {
            pagina_padrao(a, i);
            uint32_t fl = 0;
            fis_t f = espaco_traduzir(e, v0 + i * PAGINA, &fl);
            if (f) fisica_ler(f, d, PAGINA);
            if (f && memcmp(a, d, PAGINA) == 0 && (fl & PG_ESCRITA) && (fl & PG_USUARIO)) iguais++;
        }
        confere(iguais == N, "as páginas voltam iguais e com os mesmos permissos");
        confere(espaco_paginas_troca(e) == 0, "nada fica na swap depois de traduzir");
    }
    troca_sacar_faixa(e, v0, v0 + N * PAGINA);
    espaco_ajustar(e, v0, PAGINA, 0, PG_ESCRITA);   /* na swap: o permisso muda na entrada */
    uint32_t fl = 0;
    espaco_traduzir(e, v0, &fl);
    confere(!(fl & PG_ESCRITA), "mprotect sobre uma página na swap se conserva");
    troca_sacar_faixa(e, v0, v0 + N * PAGINA);
    confere(espaco_tirar(e, v0 + PAGINA) == 0 && !espaco_existe(e, v0 + PAGINA), "tirar uma página da swap a solta");
    espaco_destruir(e);
    troca_est_t t;
    troca_estatisticas(&t);
    klog("[TESTE] troca: saidas %u entradas %u rejeitadas %u almacen %u paginas, %u na swap\n",
         t.saidas, t.entradas, t.rejeitadas, t.armazem_paginas, t.paginas);
    confere(t.paginas == 0 && t.armazem_paginas == 0, "o almacén fica vazio");
    confere(memfisica_livres() + memfisica_livres_alta() + 1 >= livres0, "destruir devolve toda a memória");
}

/* D614 (h611 travas): tareas del kernel (con las interrupciones puestas, como el Wi-Fi, la del
 * vaciado de la caché o la del USB: el tic puede quitarles la CPU en cualquier punto) toman y
 * sueltan sin parar un mismo cerrojo (primero dos, luego tres), compitiendo como la sesión, la tarea Wi-Fi y la caché al
 * arrancar el escritorio del HP 745 G3. Dentro, cada una comprueba que está sola. Si el tic se las
 * lleva entre «está libre» y «es mío» (o entre «queda reservado» y la cuenta de los que esperan),
 * otra lo toma también: dos dueños, y al soltarlo el primero («no es mío») queda tomado para
 * siempre y todo lo que lo use se para. */
static trava_t trava_prova;
static volatile int prova_dentro, prova_violacoes, prova_vivas;
static volatile uint32_t prova_voltas;

static void tarefa_trava(void *arg)
{
    (void)arg;
    uint32_t fim = relogio_tiques() + 3 * TIQUES_POR_SEGUNDO;
    uint32_t semente = (uint32_t)processo_atual()->pid * 2654435761u;
    while ((int32_t)(relogio_tiques() - fim) < 0) {
        trava_pegar(&trava_prova);
        if (prova_dentro++ != 0) prova_violacoes++;
        semente = semente * 1103515245u + 12345u;
        for (volatile uint32_t k = (semente >> 16) & 1023; k; k--) ;   /* un poco de trabajo dentro */
        prova_dentro--;
        trava_soltar(&trava_prova);
        prova_voltas++;
        semente = semente * 1103515245u + 12345u;
        for (volatile uint32_t k = (semente >> 16) & 255; k; k--) ;    /* y un poco fuera */
    }
    prova_vivas--;
}

static void teste_travas(void)
{
    /* Dos y luego tres: con dos, quien llega a un cerrojo reservado y es expulsado mientras cuenta a los que
     * esperan ve, al volver, que ya no espera nadie (el otro lo tomó) y lo tomaba también. */
    for (int ronda = 2; ronda <= 3; ronda++) {
        prova_vivas = ronda;
        for (int i = 0; i < ronda; i++) tarefa_kernel("trava-prova", tarefa_trava, NULL);
        uint32_t limite_r = relogio_tiques() + 30 * TIQUES_POR_SEGUNDO;
        while (prova_vivas > 0 && (int32_t)(relogio_tiques() - limite_r) < 0)
            cpu_espera();
        if (prova_vivas) break;
    }
    klog("[TESTE] travas: %u vueltas, %d veces dos dentro, cerrojo al final: profundidad %d (pid %d)\n",
         prova_voltas, prova_violacoes, trava_prova.profundidade, trava_prova.pid_dono);
    confere(prova_vivas == 0, "las tareas terminan (nadie se queda esperando el cerrojo)");
    confere(prova_violacoes == 0, "nunca hay dos dentro del cerrojo");
    confere(trava_prova.profundidade == 0, "el cerrojo queda libre al final");
    confere(prova_voltas > 1000, "las tareas avanzan");
}

/* D614 (h611 travas): el vigía de trava.c. Una tarea toma un cerrojo y se duerme sin plazo (como un dueño al que
 * nadie despierta); otra lo espera. A los 30 s el vigía tiene que dejar en el registro el estado de los dos. */
static trava_t trava_presa;
static const char canal_presa = 0;

static void tarefa_presa(void *arg)
{
    (void)arg;
    trava_pegar(&trava_presa);
    int_desliga();
    bloquear(&canal_presa);   /* nadie llama nunca a acordar(&canal_presa) */
    ceder();
}

static void tarefa_esperar_presa(void *arg)
{
    (void)arg;
    trava_pegar(&trava_presa);
}

static void teste_vigia_travas(void)
{
    tarefa_kernel("trava-presa", tarefa_presa, NULL);
    relogio_dormir_ms(100);
    tarefa_kernel("trava-espera", tarefa_esperar_presa, NULL);
    klog("[TESTE] vigia: cerrojo %p tomado por una tarea dormida; se espera al vigia (30 s)\n", (void *)&trava_presa);
    relogio_dormir_ms(36000);
    confere(trava_presa.profundidade == 1, "el cerrojo sigue tomado");
}

static const autoteste_t testes[] = {
    { "divisao", teste_divisao },
    { "relogio", teste_relogio },
    { "memoria", teste_memoria },
    { "teclado", teste_teclado },
    { "teclado_es", teste_teclado_es },
    { "teclado_la", teste_teclado_la },     { "teclado_pt", teste_teclado_pt },
    { "teclado_us", teste_teclado_us },     { "teclado_usintl", teste_teclado_usintl },
    { "teclado_uk", teste_teclado_uk },     { "teclado_fr", teste_teclado_fr },
    { "teclado_de", teste_teclado_de },     { "teclado_it", teste_teclado_it },
    { "sgfs", teste_sgfs },
    { "paginacao", teste_paginacao },
    { "falta_pagina", teste_falta_pagina },
    { "tarefas", teste_tarefas },
    { "anel3", teste_anel3 },
    { "grafico", teste_grafico },
    { "sem_irq12", teste_sem_irq12 },
    { "usb_setores", teste_usb_setores },
    { "smp", teste_smp },
    { "troca", teste_troca },
    { "travas", teste_travas },   /* D614 (h611) */
    { "vigia_travas", teste_vigia_travas },   /* D614 (h611) */
};

void autoteste_executar(const char *nome)
{
    for (unsigned i = 0; i < sizeof testes / sizeof testes[0]; i++) {
        if (txt_compara(nome, testes[i].nome) == 0) {
            klog("[TESTE] inicio %s\n", nome);
            falhas = 0;
            testes[i].funcao();
            if (falhas)
                klog("[TESTE] %s FALHOU (%d)\n", nome, falhas);
            else
                klog("[TESTE] %s ok\n", nome);
            return;
        }
    }
    klog("[TESTE] desconhecido: %s\n", nome);
}
