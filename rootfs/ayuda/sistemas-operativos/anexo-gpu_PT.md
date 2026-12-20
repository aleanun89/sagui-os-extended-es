<!-- categoria: Conoce SaguiOS/Sistemas operativos; orden: 14; titulo: Anexo, como se programa uma GPU de verdade -->
# Anexo, como se programa uma GPU de verdade

[Español](anexo-gpu.md) · [Português](anexo-gpu_PT.md) · [English](anexo-gpu_EN.md)

> O capítulo 11 explica o que uma GPU faz pela área de trabalho e pelos jogos. Este anexo desce um andar: o que há dentro, como o
> driver fala com ela (ordens em um anel, cercas, microcódigo, uma tabela de páginas própria, relógios) e por que, às vezes, a CPU ganha. Todos os
> exemplos são do código do SaguiOS. Parte do código ainda vive na branch de trabalho `v8.5.9r3-gcn3d` (D608 e D618, **experimental**,
> testado em um único notebook real): as citações a esses arquivos levam o número de linha dessa branch.

## 1. O que há dentro de uma GPU

Uma GPU não é «um processador gráfico»: é uma placa (ou um pedaço do chip de uma APU) com **vários motores** que trabalham ao mesmo tempo e
dividem o trabalho, cada um com sua própria fila de ordens:

- **Motor de cópia (DMA, na AMD o SDMA).** Move blocos de memória, preenche retângulos, escreve uma palavra. Não sabe desenhar, mas
  copia a vários GB/s sem gastar CPU. É o que o 2D do SaguiOS usa nas Radeon GCN (`kernel/dispositivos/gcn_sdma.c:165-176`).
- **Motor gráfico (GFX).** Executa triângulos e sombreadores. Na AMD quem o conduz é o **CP** (*command processor*), um microcontrolador que lê
  pacotes e os distribui ao pipeline. As ordens se chamam pacotes **PM4** (`kernel/inc/gcn_pm4.h:22-24`).
- **Motor de computação.** O MEC da AMD, para programas que não desenham nada. O SaguiOS não o usa: o microcódigo do MEC (256 KB) não é carregado
  (D618).
- **Controlador de tela (DCE na AMD).** Lê o framebuffer da memória e gera o sinal de vídeo, sem que nem o SDMA nem o CP
  intervenham. Um driver precisa saber **qual** controlador está mostrando **qual** superfície antes de escrever nela:
  `gcn_sdma_crtc_mostra` compara tamanho, formato, passo e endereço com o que a BIOS deixou configurado (`kernel/dispositivos/gcn_sdma.c:56-68`).

**Por que a CPU não «chama funções» da GPU.** Uma chamada de função salta para código que roda no mesmo processador e compartilha sua
pilha. A GPU é outro processador, com outro conjunto de instruções e outra velocidade; a CPU não pode esperá-la parada a cada operação.
A forma de falar é a do capítulo 9: a CPU **escreve ordens na memória** e **avisa** por um registrador (E/S mapeada em memória,
MMIO); a GPU as lê por conta própria (DMA) e, quando termina, deixa uma marca. É um sistema de filas entre dois processadores, não uma chamada.

**A memória.** Uma GPU de mesa traz sua própria **VRAM** (memória de vídeo) e a CPU só a enxerga por uma janela do barramento (o BAR 0 do
PCI). Uma APU (CPU e GPU no mesmo chip, como o notebook dos testes) não tem memória à parte: a BIOS **rouba** um pedaço da RAM
(512 MB no HP EliteBook 745 G3) e a GPU o trata como sua VRAM (D608, ponto 6). Para a GPU essa memória tem endereços próprios, os
do **controlador de memória** (MC): não são os físicos da CPU. No 745 G3 a «VRAM» do MC começa em `0xF4_0000_0000`, enquanto a CPU
vê essa mesma memória roubada no físico `0xA000_0000` (D618). Traduzir entre os dois mundos faz parte do trabalho do driver.

## 2. Anéis de ordens e cercas

O método universal é um **anel** (buffer circular) na memória com dois ponteiros, e cada um tem **um único escritor**:

- `wptr` (ponteiro de escrita): quem o move é a **CPU**, a produtora; ela o escreve em um registrador da GPU para avisar.
- `rptr` (ponteiro de leitura): quem o move é a **GPU**, a consumidora, e o deixa para a CPU em um registrador ou, melhor, na memória.

```
   ring (circular, N words)
   +----+----+----+----+----+----+----+----+----+----+
   | P0 | P0 | P0 | P1 | P1 | .. | .. | .. | .. | .. |
   +----+----+----+----+----+----+----+----+----+----+
          ^                   ^
          |                   |
        rptr                wptr
       (GPU)               (CPU)

   CPU:  free = (rptr - wptr - 1) & (N - 1)
         ring[wptr] = word;  wptr = (wptr + 1) & (N - 1)
         NOP ... NOP;  barrier;  WPTR register = wptr
   GPU:  while (rptr != wptr) { run packet; rptr++ }
         FENCE packet: memory[addr] = seq
```

A CPU faz quatro coisas: olha quanto há livre, escreve o pacote em `ring[wptr]` e avança `wptr`, preenche com `NOP` até o alinhamento
e põe uma barreira de escrita antes de escrever o registrador `WPTR`: é a «campainha». A GPU lê pacotes enquanto `rptr != wptr`, executa
cada um e avança `rptr`. A cerca é mais um pacote: ao chegar a ele, o motor escreve um número na memória.

Isto é o produtor e consumidor do capítulo 7 (seção 1.8), mas **sem semáforos nem travas**: com um único produtor e um único
consumidor, e cada ponteiro com um único escritor, não há condição de corrida. A CPU vê um `rptr` que pode estar **atrasado** (a GPU já
avançou, mas a CPU não o leu de novo), e isso só a deixa prudente: acha que há menos espaço do que há. Como o ponteiro só
cresce, um valor velho é sempre um **limite inferior** e é seguro. O SaguiOS aproveita isso para não pagar uma leitura cara por pacote
(`kernel/dispositivos/acel_gcn_sdma.c:218-221`).

O código real, sem comentários (`kernel/dispositivos/acel_gcn_sdma.c:275-295`):

```
static uint32_t rptr_lido(void)
{
    uint32_t b = rptr_registro ? rd(SDMA_RB_RPTR) : ler_ctrl(CTRL_RPTR);
    return (b >> 2) & (RING_DW - 1);
}
static uint32_t livre(void) { return (rptr_lido() - wptr - 1) & (RING_DW - 1); }

static void emitir(uint32_t v)
{
    ring[wptr] = v;
    wptr = (wptr + 1) & (RING_DW - 1);
    if (livre_anel) livre_anel--;
}

static void submeter(void)
{
    while (wptr & (SDMA_ALINHA_DW - 1)) emitir(SDMA_NOP);
    hdp_vaciar();
    wr(SDMA_RB_WPTR, wptr << 2);
}
```

Três detalhes que são sistemas operacionais puros:

- **O anel tem tamanho potência de 2** e os índices são mascarados (`& (RING_DW - 1)`) em vez de usar `%`. O anel do SDMA ocupa
  64 KB, ou seja, 16 384 palavras (D608, ponto 4). **Uma palavra fica sempre livre** (`- 1`) para distinguir «vazio» de «cheio».
- **`hdp_vaciar()` é uma barreira.** A CPU escreve o anel por uma via com combinação de escrita (o HDP, a «via de dados do hospedeiro» da
  GPU; seção 4); se não esvaziasse as escritas pendentes antes de tocar `wptr`, a GPU poderia ver o ponteiro novo e ler um anel velho. É o
  mesmo problema de ordem de memória do capítulo 7, entre dois processadores diferentes.
- **`rptr` pela memória.** O motor escreve seu ponteiro de leitura em uma página de controle nossa (`RPTR_WRITEBACK`, D608) porque ler o
  registrador pelo barramento custa um esvaziamento e uma leitura sem cache, de 1 a 2 us (comentário em `kernel/dispositivos/acel_gcn_sdma.c:218-220`).

### 2.1 A cerca

Como a CPU sabe que a GPU terminou? **Não sabe:** põe uma **cerca** (*fence*) no anel, um pacote que, ao ser executado, escreve um
número em um endereço de memória. Quando esse número aparece, tudo o que veio antes terminou. É um semáforo que o hardware levanta
(`kernel/dispositivos/gcn_sdma.c:199-207` é o pacote; a espera, `kernel/dispositivos/acel_gcn_sdma.c:334-346`):

```
static bool esperar_valla(uint32_t ms)
{
    uint32_t p[SDMA_PKT_VALLA_DW];
    seq++;
    if (!pacote(p, sdma_pkt_valla(p, mc64(mc_ctrl + CTRL_VALLA * 4), seq))) return false;
    submeter();
    acel_prazo_t pz;
    acel_prazo(&pz, ms);
    while (ler_ctrl(CTRL_VALLA) != seq)
        if (acel_prazo_esgotado(&pz)) { diagnostico("tiempo agotado esperando la valla"); return false; }
    pendente = false;
    return true;
}
```

É uma espera ocupada (capítulo 7, 1.10) com **prazo**: nada do que o kernel esperaria de uma GPU pode ser infinito, porque uma GPU
travada não avisa (neste driver não há interrupções: capítulo 9, «polling»). Um número crescente (`seq`) em vez de um booleano evita
confundir a cerca de agora com a de antes, como um carimbo de tempo.

**A cerca do motor gráfico é mais sutil.** No pipeline 3D há trabalho pela metade em muitas etapas e caches de escrita. O pacote PM4
`EVENT_WRITE_EOP` com `CACHE_FLUSH_AND_INV_TS` escreve o número só quando tudo o que veio antes **terminou e seus caches foram esvaziados para a memória**
(`kernel/dispositivos/gcn_pm4.c:116-126`): se a CPU lesse a imagem logo depois de uma cerca que não esvaziasse caches, veria pixels velhos.

**Os pacotes** são palavras com um cabeçalho que diz que ordem é e quanto mede. No SDMA, o código da operação vai nos 8 bits
baixos, um subcódigo nos seguintes e dados extras nos 16 altos (`SDMA_CABECA`, `kernel/inc/gcn_sdma.h:91`); um `COPY` linear ocupa 7
palavras (cabeçalho, bytes, ordem de bytes, origem de 64 bits e destino de 64 bits). No PM4 o cabeçalho leva um tipo 3 nos 2 bits
altos, a operação nos bits 8 a 15 e o número de palavras nos 14 seguintes (`GCN_PM4`, `kernel/inc/gcn_pm4.h:23`). Cada família
tem seu próprio formato: por isso há um driver por família (capítulo 11).

## 3. Microcódigo e firmware

Os motores não são circuitos fixos: o SDMA e o CP são **microcontroladores** (na AMD, «F32») que executam um programa interno, o
**microcódigo**, que interpreta os pacotes do anel. Esse programa é carregado **pelo driver** ao iniciar, para que se possa corrigir
um defeito do motor ou ampliá-lo distribuindo um arquivo novo, sem mudar a placa. Sem ele, o anel fica sem ser lido: o motor
«não lê o anel» (mensagem do teste, `kernel/dispositivos/acel_gcn_sdma.c:662-666`).

A carga direta do SaguiOS (D608, ponto 3) é: parar o motor (`HALT`), escrever 0 em `SDMA0_UCODE_ADDR`, despejar o programa palavra a
palavra por `SDMA0_UCODE_DATA`, escrever a versão em `ADDR` e iniciar. Como na inicialização (capítulo 2), é preciso trazê-lo de algum lugar antes
de tudo estar em marcha: vem do **ramdisk**, que já está na memória quando o 2D começa, sem esperar o sistema de arquivos (D608, ponto 2).

**Nunca se carrega às cegas um arquivo que vai ser executado por um processador com acesso à memória.** Antes de tocar na placa, o kernel
analisa o cabeçalho de 48 bytes (`kernel/dispositivos/gcn_sdma.c:83-115`): o tamanho declarado deve ser o do arquivo; a versão do cabeçalho,
a esperada; o bloco de hardware (IP) deve ser o do SDMA dessa família e não outro; o microcódigo deve ser de palavras inteiras e
ficar **dentro** do arquivo (um deslocamento que sai dele permitiria ler memória alheia). E depois, tamanho e **CRC-32** do arquivo
inteiro contra uma tabela (`kernel/dispositivos/gcn_sdma.c:134-150`): `carrizo_sdma.bin` mede 10 624 bytes e seu CRC-32 é `0xC438A53C`; um
diferente não é carregado. O CRC-32 é o do zlib, calculado bit a bit (`kernel/dispositivos/gcn_sdma.c:70-78`); o campo `crc32` do
cabeçalho da AMD não é esse e não se usa para validar.

**Licença.** Esses `.bin` são do *linux-firmware* e não são software livre: a `LICENSE.amdgpu` permite redistribuí-los **só em binário, sem
mudanças e com o aviso**, e proíbe a engenharia reversa. Por isso vivem à parte (`firmware/amdgpu/`), são baixados com um script que confere
seus SHA-256, não entram na imagem com `SEM_FIRMWARE=1` e estão registrados em `docs/terceros.md` (D073). Sem firmware, o 2D dessas
placas diz que falta e a CPU copia: **o sistema funciona igual, só mais devagar**.

## 4. Memória: VRAM, memória roubada e a GART

### 4.1 Ler da VRAM é lentíssimo

A CPU vê a VRAM por uma janela do barramento. Essa memória não pode ser colocada em cache como a RAM (a GPU escreve nela sem avisar a CPU), então
é mapeada **sem cache** ou com **combinação de escrita** (WC, `kernel/mem/wc.c:4-8`, D057):

- **Escrever** com WC é rápido: a CPU junta as escritas em um buffer de 64 bytes e manda a linha inteira de uma vez.
- **Ler** não tem conserto: cada leitura é uma viagem de ida e volta pelo barramento, uma palavra por vez, e a CPU espera a resposta.

Os números medidos no 745 G3 (D618, resultados de 2026-12-03) dizem melhor que qualquer explicação: trazer um quadro da tela para
a RAM do programa (a «volta») custou **521 us pela GPU e 141 ms pela CPU**, umas 270 vezes mais; o despejo no sentido contrário
(RAM para a tela, que a CPU faz escrevendo) foi **464 us pela GPU e 394 us pela CPU**, quase empatado. A assimetria é toda a lição: uma CPU
escreve na VRAM a ~5 GB/s e quase não consegue lê-la. Por isso um sistema gráfico desenha em um buffer de trás na RAM e só **copia** para
a tela (capítulo 11, seção 1.8), e por isso a leitura da VRAM é deixada para a GPU quando possível.

### 4.2 A GART: uma tabela de páginas para a GPU

Para que a GPU copie **de ou para a RAM do sistema** (o buffer de trás, o quadro de um programa) ela precisa poder endereçá-la. Mas a RAM do
PC está dividida em páginas de 4 KB espalhadas (capítulo 6): não existe um pedaço contíguo de vários megas. A solução é a mesma
da CPU: uma **tabela de páginas**. A **GART** (*graphics address remapping table*) é a tabela de páginas do motor gráfico: uma janela de
endereços do MC em que cada página é traduzida para uma página física qualquer da RAM.

```
  GPU address (MC)                       table (in stolen memory)               system RAM
  +-----------------------+            +-----+--------------------+
  | 0xFF_0000_0000 + i*4K |--- i ----->| PTE | phys page | V S N L E |-----> 4 KB page
  +-----------------------+            +-----+--------------------+          (anywhere)
        64 MB window                     16384 entries of 8 bytes
        (16384 pages)                    flat table, no second level

   i = (address - base) >> 12
   V valid, S system memory, N snoop, L read, E write
```

À esquerda, o endereço que a GPU usa (uma janela do MC); no centro, a tabela, com uma entrada de 8 bytes por página; à direita, a
página de 4 KB da RAM do sistema, que pode estar em qualquer lugar. O índice é `i = (endereço - base) >> 12`, e os cinco bits da
entrada são: válida (V), memória do sistema (S), *snoop* (N), leitura (L) e escrita (E).

Os números são os do 745 G3 (D618, r3a): janela de 64 MB no MC `0xFF_0000_0000` (16 384 páginas), tabela plana de 128 KB na memória
roubada (`PAGE_TABLE_DEPTH` 0, um único nível; compare com os dois níveis do x86 do capítulo 6, que existem porque o espaço é muito
maior). Uma entrada é o endereço físico mais cinco bits (`kernel/dispositivos/gcn_gart.c:41-45`):

```
uint64_t gcn_gart_pte(uint64_t fis, bool escrita)
{
    if (!fis || (fis & 0xFFFu) || (fis >> 40)) return 0;
    return fis | GCN_PTE_VALIDA | GCN_PTE_SISTEMA | GCN_PTE_SNOOP | GCN_PTE_LER | (escrita ? GCN_PTE_ESCREVER : 0u);
}
```

Uma página desalinhada, nula ou acima de 40 bits **não produz entrada** (devolve 0). O bit *snoop* faz a GPU consultar o cache da
CPU ao ler ou escrever essa página: assim a CPU não precisa esvaziar seu cache antes de a GPU ler o que ela acabou de escrever (o mesmo
problema de coerência do DMA do capítulo 9). A janela, a tabela e as entradas são ativadas com 14 registradores em uma ordem fixa e, ao
desligar, restauradas na ordem inversa (`kernel/dispositivos/gcn_gart.c:104-143`).

**Antes da GART das GCN houve a das Radeon R5xx** (D387, `kernel/dispositivos/acel_radeon.c:255-290`): a mesma ideia com uma
janela de 16 MB (4096 páginas) e uma tabela de 16 KB na VRAM. A diferença importante é o uso: ali a GPU só **lê** da RAM (o
despejo do buffer de trás), e só a «volta» (D391) abre páginas com escrita, durante uma ordem e não mais.

### 4.3 Falhas de página e a TLB da GPU

O que acontece se a GPU toca uma página que **não está na tabela**: na CPU, uma exceção e o kernel decide (capítulo 6, 1.4). Uma GPU
no meio de um pipeline não pode ser parada e retomada com tanta facilidade (há milhares de threads em voo), então um driver simples evita
a falha por construção: **todas as páginas que a ordem vai usar estão mapeadas antes de enviá-la** e continuam ali até a cerca
confirmar que acabou. No SaguiOS se acrescenta uma rede de segurança: o contexto 0 da memória virtual da GPU ativa `RANGE_PROTECTION_FAULT_ENABLE_DEFAULT` e
toda entrada não usada aponta para uma **página de preenchimento somente leitura** (seção 8): um acesso perdido lê lixo conhecido e nunca
escreve em lugar nenhum.

**A TLB.** A GPU guarda traduções na sua própria TLB (capítulo 6, 1.3), e **não percebe** que o kernel mudou a tabela. Depois de
mudar entradas é preciso **invalidá-la**: nas GCN, `VM_INVALIDATE_REQUEST` e um esvaziamento do HDP (D618); nas R5xx, ligar e
desligar um bit de controle, e o Linux faz isso **duas vezes** por um defeito do hardware (`kernel/dispositivos/acel_radeon.c:405-414`). Além disso, é preciso
garantir que as escritas da tabela já chegaram à memória antes de invalidar: `gart_vaciar` relê a última entrada para empurrá-las
(`kernel/dispositivos/acel_radeon.c:503-509`). É a mesma disciplina do `invlpg` da CPU, com dois processadores.

## 5. Relógios e energia

Um motor gráfico moderno tem uma escada de **estados de desempenho** (relógio e tensão do motor, SCLK na AMD): em repouso fica no
mais baixo para gastar pouco e esfriar. Uma **unidade de gestão de energia**, o **SMU** nas APU da AMD, é outro microcontrolador com
uma caixa de correio: o driver lhe manda mensagens («suba o piso do relógio», «ligue o DPM») e o SMU muda relógios e tensões, vigiando
a temperatura.

O SaguiOS faz isso com apenas seis mensagens (`GetFeatureStatus`, `GetMaxSclkLevel`, `SetSclkSoftMin`, `SetSclkSoftMax`,
`EnableAllSmuFeatures` e `DisableAllSmuFeatures`), com um prazo para cada resposta e uma regra: **se uma mensagem não responde, não se manda
nenhuma mais** nessa inicialização (D618, r3b). É o modelo de drivers do capítulo 9 outra vez: falar com um dispositivo que pode não
responder, com prazo e com volta atrás.

**Por que uma GPU com o relógio no mínimo perde para a CPU.** A BIOS do 745 G3 deixa o DPM da SCLK desligado e no nível 0. A medida comum
do 2D deu cerca de **815 us pela GPU contra cerca de 340 us pela CPU**. Subindo a SCLK do nível 0 ao 5 (394 us para mudar) a cópia do
autoteste passou de **813 a 569 us**, e o motor ganhou velocidade (preenchimento de 8,6 a 10,5 GB/s; cerca vazia de 10,4 a 4,8 us). Mas:

- **a CPU continuou ganhando** (342 us): o custo de cada pacote não é de relógio do motor, é do barramento (seção 6); e
- **a temperatura em repouso subiu de uns 50-57 °C para 74-75 °C**, quando o limite fixado para a CPU é 82 °C e o equipamento é um
  notebook que deve poupar bateria.

Então **um relógio fixo no máximo não serve**. A decisão (D618) foi uma política: `kconfig smu_gcn=libre` liga o DPM e deixa o SMU
subir sozinho com a carga, e um piso alto só enquanto houver trabalho 3D. É o mesmo problema da CPU do capítulo 12 (seção 1.13)
e do escalonamento do capítulo 5: subir o relógio quando há trabalho e baixá-lo quando não há. Nas Radeon R5xx o equivalente é um
**governador** em `kernel/gui/gpu_energia.c:4-11` (D399): a cada 100 ms sobe um estado se o 3D ou o 2D trabalham sem parar por 300 ms,
desce um após 2 s em repouso e não muda duas vezes em menos de 1 s, para que a histerese evite o vaivém entre estados.

## 6. Quando a GPU compensa?

Em 2D, muitas vezes **não**. Cada pacote enviado à GPU tem um custo fixo: escrevê-lo, avisar com o `wptr`, o motor buscá-lo, executá-lo
e escrever a cerca. No 745 G3, uma cerca sozinha custa uns 10,6 us e 44 linhas copiadas por uma subjanela levaram 65 us (D618,
ponto de partida), embora o motor copie a ~4,5 GB/s. Uma CPU moderna escreve na VRAM por WC a ~5 GB/s **sem custo fixo**. Uma conta:

```
  fixed_cost x speed = 10.6 us x 4.5 GB/s = 47.7 KB
```

É um critério grosseiro: enquanto a cópia não passar de uns 48 KB, o custo fixo domina o tempo total e a CPU, que não o tem, costuma
ganhar (o exercício 5 faz a conta exata). As cópias da área de trabalho (um botão, um cursor, uma linha de texto) costumam ficar abaixo disso.

**O autoteste comum** faz duas coisas **antes de dar o acelerador por bom** (`kernel/gui/acel2d.c:1232-1242`): primeiro, que a GPU dê
**os mesmos pixels** que a CPU em muitas ordens (D195; o completo lança 160 ao acaso); segundo, que **compense**:

```
lenta = us_gpu_boot > us_cpu_boot + us_cpu_boot / 2;
```

`comparar_velocidade` (`kernel/gui/acel2d.c:829-909`) faz 8 cópias pela GPU e as mesmas pela CPU (escrevendo o retângulo com a
cópia rápida) e compara os tempos. Se a GPU é mais de 50 % mais lenta, fica a CPU e o motivo é anotado (`[ACEL2D] velocidad: ...
la GPU es mas lenta, se queda la CPU`). Não é uma lista de placas: é uma **medida na máquina de verdade**, porque a mesma coisa dará
diferente em uma máquina virtual com KVM, em uma APU e em uma dedicada. A decisão D244 acrescenta que uma placa *não confirmada* passa pelo autoteste
completo antes de ser usada. A Intel Gen9 (D434, medida na D438) é outro exemplo: o 2D pelo blitter funciona e **empata** com a CPU no autoteste, mas 8
cópias de 1912x44 levam 4782 us contra 191-208 us da CPU, e a camada decide sozinha ficar com a CPU. E mesmo que as cópias pequenas percam, o motor pode ficar só
para o despejo e a volta, onde sim ganha (D618).

O que compensa é o que é **grande e o que a CPU não faz bem**: o despejo da tela inteira, a volta do quadro (a seção
4.1), o 3D (capítulo 11, onde guardar os vértices na GPU levou a cena do mundo de 46 a 206 quadros por segundo na D457) e os sombreadores.

## 7. Os sombreadores vistos do driver

Um sombreador (capítulo 11, 1.10) é um programa que roda **na GPU**, com seu próprio conjunto de instruções. O driver precisa
**gerar código de máquina** para esse processador, como um montador (o anexo de assembly x86 deste curso), mas para a ISA da
GCN. O codificador é `kernel/dispositivos/gcn_isa.c:1-137`. Por exemplo, uma instrução do tipo SOPP (controle, sem operandos de dados) é uma
palavra de 32 bits: um prefixo fixo `0xBF8`, a operação nos bits 16 a 22 e um número de 16 bits (`kernel/dispositivos/gcn_isa.c:31-39`):

```
static bool sopp(gcn_isa_t *b, uint32_t op, uint32_t simm16)
{
    if (simm16 > 0xFFFFu) return falha(b);
    return emitir(b, 0xBF800000u | op << 16 | simm16, SEM_W1, false, 0);
}

bool gcn_s_endpgm(gcn_isa_t *b) { return sopp(b, 0x01u, 0); }
```

`s_endpgm` («fim do programa») é a operação 1 e dá a palavra `0xBF810000`: todo sombreador termina assim (ver `kernel/dispositivos/gcn_isa.c:120`).
Outros formatos (VOP2, VOP3, SMEM, MUBUF, MIMG) têm 32 ou 64 bits, mais uma constante literal opcional: o comprimento é ditado pelo formato,
como no x86 do anexo de assembly, só que aqui não há prefixos a decodificar.

**Como saber que o codificador está correto sem uma GPU à frente?** O oráculo é um compilador já existente: o teste
`tests/gcn3d_unidad.c:546-559` (branch r3) compara o codificador **byte a byte** com 44 casos dos testes de montador do **LLVM 17** (para
`s_endpgm`, `00 00 81 bf`, em little-endian). É um **teste diferencial**: duas implementações independentes (LLVM e a nossa) têm que
dar o mesmo. Os dois sombreadores do triângulo de teste (um VS de 10 palavras e um PS de 12) terminam igual. Depois, os autotestes do
SaguiGL (D490, D491, D518) comparam o que a GPU desenha com o que a CPU desenha, para os sombreadores de verdade.

## 8. Segurança: uma GPU é um dispositivo DMA

Uma GPU com acesso à memória é um **dispositivo DMA** (capítulo 9, 1.3) que **não obedece às permissões da CPU**: lê e escreve por
endereços físicos, sem passar pelo modo usuário nem pela MMU dos processos. Se um programa consegue que uma ordem diga «copie aqui»,
e «aqui» é o kernel, a GPU escreve onde a CPU não deixaria (capítulo 12, princípios de projeto seguro). Em um PC moderno quem evita isso é uma **IOMMU**
(VT-d da Intel, AMD-Vi), que traduz e filtra os endereços de cada dispositivo. **O SaguiOS não usa IOMMU**: a proteção é do driver, e
se baseia nestas regras, que podem ser lidas no código:

- **Nada antes de conferir.** Antes de escrever um registrador, a D608 (ponto 8) confere o modelo exato, o microcódigo, os BAR, que o
  MMIO responda, que controlador mostra a tela e que a memória virtual esteja desligada. Toda espera tem prazo.
- **Tudo dentro da VRAM, conferido.** No 2D pelo SDMA, todos os endereços são conferidos dentro da «VRAM» do MC e abaixo de
  4 GB (D608, pontos 6 e 7): um endereço mal calculado não pode sair para a RAM do sistema. Nas placas dedicadas o
  *bus mastering* do PCI é desligado enquanto o SDMA é nosso.
- **A GART planejada.** `gcn_gart_planejar` rejeita qualquer plano em que a GART caia dentro da VRAM, a tabela não esteja dentro da
  VRAM alinhada, ou a página das falhas não valha (`kernel/dispositivos/gcn_gart.c:47-71`).
- **Toda a tabela, de início, para uma página de preenchimento somente leitura** (D618), que é também a das falhas. Um acesso perdido lê um
  lixo conhecido e **não escreve em lugar nenhum**; só as páginas do programa que acabaram de ser conferidas são abertas, **com escrita
  só na região da volta** e só enquanto dura a ordem (depois voltam ao preenchimento).
- **Teste antes de dar escrita.** Antes de apontar qualquer coisa com escrita, o SDMA copia 64 bytes da página de preenchimento pela GART para a
  página de controle; se não forem os esperados, a GART é solta e tudo segue pela CPU (D618).
- **Uma limitação que se reconhece.** A GART das R5xx **não olha** os bits de leitura e escrita das entradas (o Linux também não
  liga a verificação): uma entrada «somente leitura» continua sendo gravável pelo motor. O que não se usa fica apontando para a
  página de preenchimento, e o motor 2D só lê da janela (`kernel/dispositivos/acel_radeon.c:499-502`). É um exemplo de por que «o
  hardware diz que protege» não basta.
- **Sem volta atrás, não se toca.** Um CP travado não se recupera sem um reinício do bloco (`GRBM_SOFT_RESET`) que o driver **nunca usa**:
  se algo der errado, o CP é parado, o 3D desligado e tudo segue pela CPU. Antes de mudar relógios, o driver lê os da BIOS: sem eles
  não há volta e nada é mudado (D399).

## 9. Experimentos no SaguiOS

Quase tudo neste anexo pode ser visto sem uma Radeon, pelo registro do kernel:

1. **`acel2d`** (sem argumentos): que acelerador se usa e por quê, ou por que se usa a CPU. **`acel2d probar --detalle`** (como
   administrador) repete o autoteste completo e despeja cópias avulsas de vários tamanhos com o tempo de cada uma pela GPU e pela
   CPU: é a curva da seção 6. Depois, **`dmesg | grep ACEL2D`** mostra as linhas `velocidad: ... GPU ... us, CPU ... us` e
   `autoprueba ...`.
2. **`kconfig`** (sem argumentos) lista as opções do kernel que são salvas e valem ao reiniciar, entre elas `gpu_energia` (`bios`,
   `bajo`, `alto`, `auto`, `dinamico`), que fixa a política da seção 5.
3. **No QEMU**, com a mesma imagem: `./run_in_qemu.sh --gpu std`, `--gpu virtio` e `--gpu vmware` (a opção está em `run_in_qemu.sh`).
   Cada uma é uma GPU virtual diferente: `vmware` tem um acelerador 2D (`kernel/dispositivos/acel_vmware.c`) e `virtio` um driver de
   tela de virtio-gpu, com 3D por VirGL se a máquina negociar (capítulo 11, D472 e D473). Compare o que diz `acel2d` (e quais
   linhas `[ACEL2D]` saem no `dmesg`) com `std`, com `vmware` e com `virtio`.
4. Uma GPU virtual **não tem os problemas deste anexo** (não há VRAM lenta, nem SMU, nem microcódigo), e essa é a lição: o que de
   verdade se programa em uma Radeon, o QEMU não emula.

## 10. Exercícios

1. (Anel) Um anel de 16 384 palavras tem `wptr = 100` e `rptr = 95`. Quantas palavras livres calcula `livre()`? Repita com
   `wptr = 5` e `rptr = 10`.
2. (Cerca) O driver manda três cópias e uma cerca com `seq = 7`. Uma leitura da página de controle devolve 6. O que se sabe de cada
   cópia? E se devolvesse 7?
3. (Ordem de memória) O que falha se `submeter()` não chamasse `hdp_vaciar()` antes de escrever `wptr`?
4. (Paginação) Uma GART de 64 MB com páginas de 4 KB: quantas entradas? Com 8 bytes por entrada, quanto ocupa a tabela? Compare-a com a
   tabela de páginas do x86 de 32 bits para 4 GB (capítulo 6, 1.8).
5. (Ponto de equilíbrio) Uma cópia pela GPU tem um custo fixo de 10 us e depois copia a 8 GB/s; a CPU copia a 5 GB/s sem custo fixo. A partir de
   que tamanho a GPU ganha? (Dica: iguale os tempos; 1 GB/s são 1000 bytes por us.) E se a GPU copiasse a 4 GB/s?
6. (Leitura da VRAM) Suponha que a volta move um quadro de 1024 x 768 x 4 bytes (capítulo 11, 1.6). Com os 521 us da GPU e os 141
   ms da CPU da seção 4.1, que velocidade média sai em cada caso? O que isso diz sobre ler uma tela pixel a pixel pela CPU?
7. (Energia, no SaguiOS) Veja `acel2d energia` (relógios, temperatura ou «sin sensor») e `kconfig`. Explique com suas palavras por
   que um relógio de GPU fixo no máximo não é uma boa política padrão, e que duas grandezas é preciso equilibrar.

## 11. Soluções

1. `livre()` é `(rptr - wptr - 1) & 16383`. Com `wptr = 100` e `rptr = 95`: `(95 - 100 - 1) & 16383` = `-6 & 16383` = **16 378** livres
   (quase tudo: o anel está quase vazio, a GPU está só 5 palavras atrás da CPU). Com `wptr = 5` e `rptr = 10`:
   `(10 - 5 - 1) & 16383` = **4** livres: a CPU deu quase a volta inteira e a GPU ainda não leu o que vem.
2. Com 6: a cerca 7 **ainda não foi executada**, e como as ordens de um anel se executam em ordem, as três cópias **podem estar pela metade
   ou sem começar**: não se sabe quais; é preciso esperar. Com 7: **as três terminaram** (e tudo o que veio antes).
3. A CPU escreve o anel por uma janela com combinação de escrita: algumas palavras podem continuar no buffer de combinação quando
   o registrador `wptr` já chegou à GPU. A GPU lê então posições do anel com dados **velhos** (lixo ou pacotes antigos) e
   executa ordens que ninguém escreveu. A barreira ordena: primeiro os pacotes, depois o aviso.
4. 64 MB / 4 KB = **16 384 entradas**; a 8 bytes, **128 KB**. A tabela x86 de 32 bits para 4 GB: 2^20 entradas de 4 bytes = **4 MB** por
   processo (capítulo 6, 1.8). A GART é 32 vezes menor: cobre só uma janela de 64 MB e é **uma** para todo o motor.
5. Com T em bytes, a GPU leva `10 + T/8000` us e a CPU `T/5000` us. Igualando: `T (1/5000 - 1/8000) = 10`, ou seja `T x 3/40000 = 10`
   e `T` = **133 333 bytes** (uns 130 KB): acima disso, a GPU ganha. Se a GPU copiasse a 4 GB/s (mais devagar que a CPU), o parêntese
   `1/5000 - 1/4000` sai negativo e **não há solução**: a GPU nunca ganharia. O custo fixo decide o tamanho mínimo, mas é a **velocidade
   de regime** que decide se a GPU algum dia ganhará.
6. Quadro: 1024 x 768 x 4 = **3 145 728 bytes** (3 MB). GPU: 3 MB / 521 us = uns **6 GB/s**. CPU: 3 MB / 141 ms = uns **22 MB/s**. Ler
   uma tela da VRAM com a CPU é umas 270 vezes mais lento que pela GPU, e 22 MB/s é uma leitura de **uma palavra por vez** com
   uma viagem pelo barramento a cada vez. Moral: a CPU **escreve** na VRAM e a **GPU** a lê.
7. A política depende de duas grandezas: **desempenho** (relógio alto, menos tempo por ordem) e **temperatura e bateria** (relógio alto,
   mais calor e consumo em repouso). O SaguiOS mediu 50-57 °C subindo a 74-75 °C em repouso com a SCLK no máximo e, por isso, deixa o relógio
   com o SMU (política dinâmica) e só pede um piso alto enquanto houver 3D.
