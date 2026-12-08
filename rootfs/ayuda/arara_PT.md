<!-- categoria: Juegos y aplicaciones; orden: 30; titulo: Arara -->
# Arara: diagramas

O **Arara** (`/apps/bin/arara`, em **Iniciar > Acessórios**) faz diagramas no estilo do Microsoft Visio, mas mais simples: fluxogramas,
redes, organogramas e esquemas feitos de figuras ligadas por conectores. Os arquivos são `.arara` (um JSON de texto legível); o diagrama
pode ser exportado para **PNG**, **SVG** e **PDF**.

    arara                       abre um diagrama vazio
    arara /ejemplos/arara/flujo.arara
    arara --abrir f.arara --png f.png --svg f.svg --pdf f.pdf     converte sem abrir a janela

## A tela

- **Esquerda, a paleta**: quatro paletas escolhidas na lista de cima. *Básicas* (retângulo, retângulo arredondado, elipse, losango,
  triângulo e texto), *Fluxograma* (início ou fim, processo, decisão, entrada ou saída, documento e banco de dados), *Rede* (PC,
  servidor, roteador, nuvem e impressora) e *Organograma* (caixa de pessoa).
- **Centro, a área de desenho**, com as abas das **páginas** em cima e a grade ao fundo.
- **Direita, o inspetor**: as propriedades do que está selecionado (texto, posição, tamanho, preenchimento, linha e espessura; nos
  conectores, o tipo e as setas). Sem seleção mostra as da página.
- **Embaixo, a barra de estado**: zoom, página, quantas coisas estão selecionadas e uma dica.

## Desenhar

1. **Arraste uma figura** da paleta até a área de desenho, ou clique nela e depois no lugar desejado. Com o ajuste à grade ligado ela cai alinhada.
2. **Clique duplo** numa figura para escrever dentro dela. *Enter* quebra a linha; *Esc* ou um clique fora termina.
3. Escolha a ferramenta **Reto** ou **Ângulo** e arraste de uma figura a outra: o conector gruda no ponto de conexão mais próximo (em
   cima, direita, embaixo ou esquerda). Com essas ferramentas os pontos de conexão aparecem. *Esc* volta ao ponteiro.
   **Ao mover uma figura, os conectores dela a acompanham.** O menu *Conector* define as setas dos conectores novos.

## Selecionar e editar

| Ação | Como |
| --- | --- |
| Selecionar uma figura ou um conector | clique; **Shift**+clique adiciona ou tira |
| Selecionar várias | arraste um retângulo no vazio, ou **Ctrl+A** |
| Mover | arraste (com ajuste à grade) ou use as setas do teclado |
| Mudar o tamanho | arraste as alças da caixa da seleção |
| Cor de preenchimento, de linha, espessura | no inspetor (o seletor de cor tem transparência) |
| Apagar | **Del** (os conectores de uma figura apagada ficam soltos onde estavam) |
| Copiar, recortar, colar, duplicar | **Ctrl+C**, **Ctrl+X**, **Ctrl+V**, **Ctrl+D** |
| Desfazer e refazer | **Ctrl+Z**, **Ctrl+Y** (até 60 passos) |

O menu **Organizar** traz **trazer para a frente** e **enviar para trás**, **alinhar** (esquerda, centro, direita, topo, meio, base)
e **distribuir** na horizontal ou na vertical (três figuras ou mais).

## A galeria de formas e ícones

Depois das quatro paletas clássicas, o seletor de bibliotecas traz a **galeria** (D538): *Formas básicas*, *Fluxo ampliado*, *UML*, *BPMN*, *Rede e infraestrutura*,
*Plantas baixas*, *Elétrico e eletrônico*, *Organograma ampliado* e *Mapas mentais* (formas próprias do SaguiOS) e, se estiverem instalados, os ícones *Tabler*, *Lucide* e
*Material Symbols* e as *Ilustrações* do Openclipart. A última entrada, *Buscar em todas as galerias*, procura em todas de uma vez.

- A **busca** da paleta filtra por nome, categoria e palavras-chave, em espanhol ou inglês, sem diferenciar maiúsculas nem acentos.
- A **roda** do mouse rola a grade de miniaturas; embaixo aparecem o nome do elemento e sua biblioteca.
- **Clique** numa miniatura e depois na tela para colocá-la, ou **arraste-a** até onde quiser.
- Uma forma da galeria se comporta como as outras: texto dentro (duplo clique), conectores colados nos quatro pontos de conexão, preenchimento, linha, espessura e tamanho no inspetor,
  copiar, colar, alinhar e desfazer. Ícones e ilustrações são vetoriais e escalam a qualquer tamanho sem perder nitidez.
- *Exportar para SVG* deixa cada elemento como um grupo com seu identificador e traçados de curvas (vetorial); PNG e PDF como sempre.
- No arquivo `.arara` uma forma da galeria é salva como `"tipo": "gal"` com `"galeria": "flujo:decision"` (biblioteca e elemento) e sua posição e tamanho. A galeria fica em `/apps/galeria`;
  se faltar, o elemento aparece como uma caixa riscada e o resto do diagrama abre normalmente.

## Conectores inteligentes

O conector **Em ângulo reto** procura sozinho um caminho com poucas esquinas que **desvia das figuras** (nunca passa por cima de uma nem encosta na sua borda) e é recalculado quando você move uma figura. Onde um
conector horizontal cruza um vertical, ele **salta** com um pequeno arco. Um conector pode ter um **rótulo** (inspetor, *Rótulo*, ou *Conector > Rótulo do conector*) que fica sobre a linha e a acompanha; *Posição do rótulo*
o desloca ao longo do caminho.

## Organização automática e guias

Com figuras selecionadas (ou todas, se não houver nenhuma), o menu **Organizar** as distribui conforme os conectores: **árvore** de cima para baixo ou da esquerda para a direita (cada figura pende da que chega a ela por um
conector e os pais ficam centralizados sobre os filhos), **fluxo** em camadas, de cima para baixo ou da esquerda para a direita (aguenta ciclos) e **círculo**. O que está bloqueado ou oculto não se move, e *Desfazer* devolve tudo.
Ao **arrastar** figuras aparecem as **guias inteligentes** (linhas magenta): alinham com as bordas e os centros das outras e igualam os espaços. *Organizar > Guias inteligentes ao mover* as liga ou desliga.

## Camadas, grupos e bloqueio

- O menu **Camadas** cria camadas (até 8), renomeia, exclui, muda a ordem e manda a seleção para a camada ativa; o que é novo vai para a camada ativa. No inspetor da página, cada camada tem seu estado:
  *Visível*, *Oculta* ou *Bloqueada*. O que está numa camada oculta não aparece, não é exportado nem selecionável.
- **Ctrl+G** agrupa as figuras selecionadas (selecionar uma figura do grupo seleciona o grupo todo); *Desagrupar* desfaz. No inspetor, um grupo tem **nome, moldura, preenchimento e linha** próprios (mudar o preenchimento
  ou a linha recolore as figuras).
- **Ctrl+L** bloqueia as figuras selecionadas: não são selecionadas nem movidas (*Camadas > Desbloquear tudo* as libera). Uma camada *Bloqueada* faz o mesmo com tudo o que é dela.

## Modelos e temas

O menu **Modelos** preenche uma página nova com um diagrama de exemplo para mudar: *Diagrama de fluxo*, *Organograma*, *Rede de escritório*, *Planta de escritório* (em duas camadas), *Mapa mental*, *Cronograma* e *Gantt simples*
(uma linha por tarefa com sua barra conforme as datas; *Gantt a partir de uma lista* pede as tarefas como `nome;AAAA-MM-DD;AAAA-MM-DD` separadas por `|`).
O menu **Tema** recolore o diagrama todo de uma vez: *Clássico*, *Oceano*, *Floresta*, *Entardecer*, *Monocromático*, *Escuro* e *Cor do sistema* (vem da cor de destaque). *Desfazer* devolve as cores.

## Zoom, grade e páginas

- A **roda** do mouse aproxima e afasta em volta do ponteiro; para rolar, arraste com o botão do meio ou com a barra de espaço.
  *Exibir > Ajustar à janela* enquadra o diagrama inteiro.
- *Grade* mostra ou oculta a quadrícula e *Ajuste* faz o que você move saltar para ela.
- Um diagrama tem até **8 páginas**: a aba **+** cria uma, o **x** da aba a elimina e as abas podem ser reordenadas arrastando.
  *Página > Mudar o nome* ou o inspetor a renomeiam.

## Exportar

*Arquivo > Exportar para PNG* salva a página atual como imagem (em dupla resolução se não for enorme), *Exportar para SVG* como desenho
vetorial e *Exportar para PDF* todas as páginas, uma por folha A4 paisagem.

- **PDF em folhas** (*Arquivo > Exportar para PDF em folhas A4, A3 ou Carta*): um diagrama grande é repartido em várias folhas em tamanho real, com **marcas de corte** nos cantos, **sobreposição** de 10 mm com as vizinhas (com uma linha onde começa)
  e o rótulo *Folha linha,coluna* com as folhas que se unem de cada lado.
- **draw.io**: *Arquivo > Importar do draw.io* abre um `.drawio` (comprimido ou não: figuras, texto, cores, conectores com seus pontos e rótulos, camadas e páginas; o que não tem equivalente aparece como um
  retângulo amarelo com um aviso) e *Exportar para draw.io* o salva (também comprimido). O Arara e o diagrams.net trocam diagramas sem perder nada. *Importar do Visio (.vsdx)* abre um `.vsdx` simples (formas básicas, texto e conectores).
  Também `arara --abrir f.drawio`. Comandos do modo sem janela: `--drawio f`, `--drawio-z f`, `--mosaico f.pdf --hoja a4|a3|carta` e `--cmd "comando"`.

## O formato `.arara`

JSON com uma lista de páginas; cada uma traz suas `figuras` (`tipo`, `x`, `y`, `l`, `a`, `relleno`, `linea`, `grosor`, `texto`) e seus
`conectores` (as figuras que ligam e o ponto de cada uma: 0 em cima, 1 direita, 2 embaixo, 3 esquerda). As cores são `#RRGGBB` ou
`#AARRGGBB`. Pode ser lido e editado à mão. Exemplos em `/ejemplos/arara/`: `flujo.arara`, `red.arara` e `organigrama.arara`.

Quando o diagrama usa camadas, grupos, figuras bloqueadas ou conectores com rótulo ou pontos, o arquivo é salvo com `"arara": 2` (acrescenta `capas`, `grupos` e, em cada figura ou conector, `capa`, `grupo`, `bloqueada`, `etiqueta`, `etq_des` e `puntos`); senão
continua sendo o formato 1 de sempre, e o Arara lê os dois.
