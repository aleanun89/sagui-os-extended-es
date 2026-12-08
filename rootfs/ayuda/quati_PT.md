<!-- categoria: Juegos y aplicaciones; orden: 31; titulo: Quati -->
# Quati: diagramação

O **Quati** (`/apps/bin/quati`, em **Iniciar > Acessórios**) diagrama folhetos, trípticos, cartazes, cartões, boletins, diplomas e calendários no
estilo do Microsoft Publisher, só que mais simples, e **exporta PDF de qualidade**: as fontes vão incorporadas, o texto é texto de verdade
(selecionável e pesquisável), os JPEG não são recomprimidos, os vetores continuam vetores e as folhas têm exatamente o tamanho pedido (com sangria e
marcas de corte para a gráfica). Seus arquivos são `.quati` (um JSON de texto legível, com as imagens incorporadas ou por caminho).

    quati                                  abre um documento vazio
    quati /ejemplos/quati/boletin.quati
    quati --plantilla folleto --pdf folheto.pdf --png folheto
    quati --abrir f.quati --pdf f.pdf --marcas --sangrado 30      PDF para gráfica (sangria em décimos de milímetro)
    quati --abrir f.quati --pdf f.pdf --pdfx x4|x1a [--icc perfil.icc --condicion FOGRA39] [--sobreimprimir] [--preflight]
    quati --plantilla tarjetas --combinar contactos.csv --hoja --pdf cartoes.pdf

## A janela

- **Em cima**: o menu, a barra de ferramentas (*Escolher*, *Texto*, *Imagem*, *Forma*, *Linha*, *WordArt*, *Tabela*...) e a barra de formato do texto
  (fonte, corpo, negrito, itálico, sublinhado, cor, alinhamento e espaçamento entre linhas).
- **À esquerda, o painel de páginas** com uma miniatura de cada uma; os botões criam, duplicam, apagam e reordenam páginas.
- **No centro, a mesa** com **réguas em milímetros** (arraste a partir de uma régua para tirar uma **guia**), margens em azul e a grade.
- **À direita, o inspetor** com as propriedades do que está escolhido (posição, tamanho, giro, preenchimento, linha, colunas, ajuste da imagem...).
  Sem nada escolhido mostra as da página: papel (A4, A5, A3, A6, Carta, cartão de visita, quadrado), orientação, margens, sangria, **páginas
  opostas**, página mestra, título e autor do documento.

## Os quadros

Tudo no Quati é um **quadro** que você coloca onde quiser e empilha em camadas. Escolha a ferramenta e **arraste na página**:

| Quadro | O que é |
| --- | --- |
| **Texto** | texto formatado: fonte, corpo, negrito, itálico, sublinhado, cor, alinhamento (também justificado), espaçamento, **colunas** e margem interna |
| **Imagem** | PNG, JPEG, GIF ou BMP; **preenche**, **ajusta** ou **estica** no quadro, com recorte |
| **Forma** | retângulo, arredondado, elipse, triângulo, losango, estrela ou seta, com preenchimento e linha com transparência |
| **Linha** | reta, tracejada ou pontilhada, com setas |
| **WordArt** | os títulos com efeitos do Pluma (20 estilos) |
| **Tabela** | linhas e colunas com a primeira linha de títulos; **clique duplo** numa célula para escrever |

Com o ponteiro: clique escolhe (Shift soma); arrastar move; as alças mudam o tamanho e a de cima **gira**; as setas do teclado movem. Em *Organizar*:
trazer para a frente, enviar para trás, **agrupar**, alinhar, distribuir e girar 90 graus. **Ctrl+C**, **Ctrl+X**, **Ctrl+V**, **Ctrl+D** (duplicar),
**Del**, **Ctrl+Z** e **Ctrl+Y** (desfazer e refazer) funcionam como sempre. Arrastar um quadro para outra página o passa para ela.

Escreva num quadro de texto com **clique duplo** (ou *Enter* se estiver escolhido); **Esc** termina. Valem as teclas de sempre (setas, Home, End, Shift
para selecionar, **Ctrl+A/C/X/V**, **Ctrl+B/I/U**). O formato vale para a seleção e, sem seleção, para o que você escrever depois; com o quadro escolhido
(sem escrever) vale para todo o seu texto.

## Texto encadeado

Quando o texto não cabe, o quadro mostra um quadradinho vermelho com «+». Há dois caminhos:

- **Organizar > Continuar em um quadro novo** cria outro quadro igual na página seguinte (e a página, se preciso) e passa para ele o texto que sobrou.
- **Organizar > Encadear com outro quadro de texto**: com um quadro escolhido, clique em outro quadro de texto **vazio** (nesta página ou em outra) e o
  texto continua nele. Os quadros encadeados trazem um quadradinho verde «>». **Quebrar o encadeamento** os separa.

## Guias, grade e ajuste

*Exibir > Ajuste à grade e às guias* faz o que você move grudar nas guias, margens, no centro e nas bordas da página. As guias saem das réguas, movem-se
arrastando e somem ao arrastá-las para fora. *Exibir > Páginas opostas* mostra as páginas duplas de um livro (a primeira página sozinha à direita). O
zoom «Tamanho real» mostra a folha a 96 pontos por polegada.

## Parágrafos, listas, tabulações e estilos

A formatação é **por parágrafo** (o que fica entre dois Enter): o menu **Formatar** e a barra de formato a aplicam aos parágrafos da seleção (ou ao do cursor) e, com o quadro selecionado
(sem digitar), a todos. **Enter** copia o formato do parágrafo para o novo.

- **Parágrafo...** (o mesmo diálogo do Pluma) e a seção *Parágrafo* do inspetor: alinhamento, espaçamento entre linhas, espaço antes e depois e recuos (esquerdo, direito e da primeira linha).
- **Marcadores e numeração**: os botões `*` e `1.` da barra ou o menu *Formatar* (disco, círculo, quadrado, traço, seta; `1.`, `1)`, `a)`, `A.`, `i.`, `I.`). **Tab** desce de nível e
  **Shift+Tab** sobe (quatro níveis); em um parágrafo sem lista, o Tab escreve uma tabulação. A numeração continua de um quadro encadeado para o seguinte e recomeça se a espécie muda.
- **Tabulações...**: escreva a posição em mm e o tipo (`i` esquerda, `c` centro, `d` direita, `p` decimal) e, se quiser preenchimento, um ponto, um hífen ou um sublinhado: `50c 120d.`
  Sem tabulações, o salto é a cada 12,5 mm.
- **Estilos com nome**: de parágrafo (Título, Subtítulo, Corpo, Legenda, Citação, Marcadores...) e de caractere (Ênfase, Importante, Código). Escolha um no combo **Estilo** da barra (ou no
  inspetor). *Formatar > Criar estilo de parágrafo a partir do parágrafo* guarda a aparência do parágrafo com um nome; *Atualizar o estilo do parágrafo* **muda o documento todo** (todos os
  parágrafos com esse estilo). Os de caractere são criados, aplicados e atualizados da mesma forma a partir do texto. Os estilos viajam no `.quati` e nos modelos.

## Tabelas

Clique duas vezes numa célula para escrever o texto (**¶** é uma quebra de linha; o texto se ajusta sozinho à largura e **a linha cresce** com ele). Em *Formatar*: **mesclar células** (linha,
coluna, linhas e colunas), **dividir células** e **fundo e borda de uma célula**. Se a tabela for mais alta que o quadro, a barra de estado e a verificação prévia avisam.

## Páginas mestras

Uma **mestra** é uma página de fundo com o que se repete: cabeçalho, rodapé, moldura, cor. *Página > Editar a página mestra* a abre (o painel lista as
mestras); ponha um quadro de texto, escreva e use *Inserir > Número de página* para o **número automático**. *Voltar às páginas* retorna. Na página, o
inspetor tem a lista **Mestra** para aplicar uma (ou nenhuma) a cada página.

## Formas, ícones e imagens prontas

O menu **Inserir** traz três entradas que abrem o seletor da **galeria comum** do SaguiOS (D538), a mesma do Arara: **Formas...** (fluxo, UML, BPMN, rede, plantas, elétrico, organograma e
mapas mentais), **Ícones...** (Tabler, Lucide e Material Symbols) e **Imagens prontas...** (ilustrações livres do Openclipart, CC0). O seletor tem uma **busca** (nome, categoria e palavras-chave, em espanhol ou inglês),
a lista de bibliotecas e uma grade de miniaturas com roda e barra; **duplo clique**, **Enter** ou *Inserir* colocam no centro da página e **Esc** cancela. É um quadro como os outros: move, gira, agrupa,
muda de tamanho e de cor (preenchimento e linha no inspetor).

São **vetoriais**: no PDF (inclusive o de gráfica) saem como traçados com suas curvas, sem nenhuma imagem, então não perdem nitidez em nenhum tamanho. Na tela e no PNG são desenhados a 200 dpi. No arquivo
`.quati` o quadro é `"tipo": "galeria"` com seu `"galeria": "tabler:home"` (biblioteca e elemento). Se a galeria (`/apps/galeria`) faltar, aparece uma caixa riscada.

## Modelos

*Arquivo > Novo a partir de um modelo* traz **folheto**, **tríptico**, **cartaz**, **cartão de visita**, **cartões (10 por folha)**, **boletim** (com
mestra e texto encadeado por três páginas), **diploma**, **calendário** e **etiquetas (24 por folha)**. São documentos comuns: mude os textos, as fontes
e as cores. Há exemplos em `/ejemplos/quati/`.

## Exportar para PDF

- **Arquivo > Exportar para PDF** cria um PDF com uma página por página do documento. **Exportar para PDF para gráfica** pergunta a **sangria** e se
  você quer **marcas de corte**: a folha do PDF cresce o necessário e traz `TrimBox` (o corte) e `BleedBox` (com a sangria).
- As **fontes** vão incorporadas (subconjunto TrueType das fontes de `/fontes`, `/apps/fuentes` e `/home/fuentes`); o **texto** é texto de verdade
  (seleciona, pesquisa e copia); as **imagens JPEG** vão como estão e as demais na sua resolução; formas, linhas e bordas são vetores; título e autor
  vão nos metadados. O **WordArt** vai como imagem com fundo transparente.
- **Exportar a página para PNG** salva uma imagem a 150 pontos por polegada.

## PDF para gráfica (PDF/X)

**Arquivo > Exportar para PDF para gráfica...** pergunta a sangria, as marcas de corte e o **perfil**; antes de exportar faz a **verificação prévia (preflight)**, que também está em
**Arquivo > Verificar antes de imprimir**:

- **PDF/X-4** (o padrão): PDF 1.6 com cor RGB (declarada como sRGB com seu perfil incorporado) e transparência; os JPEG continuam sem ser recomprimidos.
- **PDF/X-1a**: só **CMYK** e **sem transparência** (a gráfica mais exigente). As cores RGB e as imagens são convertidas para CMYK; **o preto puro é K 100 %**, também o do texto (com a caixa
  *Sobreimprimir o texto preto* ele é sobreimpresso); o que tem transparência (WordArt, cores com alfa) é **achatado** em uma imagem a 300 ppp.
- Nos dois: **perfil de saída ICC incorporado** (`OutputIntent`), metadados XMP, `Trapped /False`, identificador do documento, `TrimBox` e `BleedBox` e todas as fontes incorporadas.

O perfil do Quati, «Quati CMYK sencillo», é gerado pelo próprio projeto (papel couché aproximado): **não é FOGRA39 nem SWOP**. Para a sua gráfica, peça o perfil dela e informe-o na caixa
*Perfil ICC de saída* (ou `--icc perfil.icc --condicion FOGRA39`): ele é incorporado como está. A **verificação prévia** avisa de imagens com menos de 150 ppp, fontes que não podem ser incorporadas,
imagens que faltam, transparência que será achatada, objetos fora da sangria ou da folha, fundos que chegam à borda sem sangria, texto menor que 5 pt ou pequeno em quadricromia e linhas finas demais.
Não há validador livre de PDF/X: a conferência final é da gráfica (Acrobat Preflight, callas...).

No PDF/X-1a, **só se achata a área transparente que tem algo por baixo** (uma transparência sobre papel em branco é só uma cor misturada, em vetores). O diálogo pergunta o
**limite de tinta total** (soma de C+M+Y+K, 300 % por padrão) e, com um `r`, o **preto enriquecido** (K 100 % recebe C60 M40 Y40). **Arquivo > Verificar um PDF já escrito...** verifica o arquivo
escrito (estrutura, `xref`, comprimentos dos fluxos, fontes, perfil e, no PDF/X, sem RGB nem transparência); também roda após exportar para a gráfica.

## Mala direta

Escreva campos com **chaves duplas** em qualquer texto, tabela ou WordArt: `{{nombre}}`, `{{correo}}`. *Arquivo > Mala direta...* pede os dados: um
**CSV** (vírgula, ponto e vírgula ou tabulação, com aspas, UTF-8 ou Latin-1; a primeira linha traz os nomes dos campos) ou uma **planilha do Macaco**
(`.mxs`: as fórmulas são calculadas). Dois modos:

- **Uma cópia por registro**: o documento inteiro se repete a cada linha (diplomas, cartas).
- **Vários por folha**: a folha tem vários espaços com o mesmo campo (cartões, etiquetas) preenchidos em ordem com linhas seguidas; a última folha deixa
  em branco os espaços que sobram.

O resultado é **um único PDF**. Há um `contactos.csv` de exemplo em `/ejemplos/quati/`.

## Imprimir

*Arquivo > Imprimir...* ainda não tem impressoras: oferece exportar para PDF para imprimir em outro computador. A impressão em rede virá depois e usará o PDF do Quati.

## Limites

Até 64 páginas, 120 quadros por página e 96 textos; o texto é Latin-1
(outros alfabetos não podem ser digitados). Imagens PNG com transparência são misturadas com branco.

## Versão portátil

O Quati compila para Linux com SDL 2 (`make -f userland/portable/Makefile APPS=quati`, veja `docs/apps-portables.md`).
