<!-- categoria: Juegos y aplicaciones; orden: 31; titulo: PlanoMini -->
# PlanoMini: desenho 2D tipo CAD

**PlanoMini** (Iniciar > Gráficos, ou `planomini [arquivo.pmini|arquivo.dxf]`) é um mini CAD 2D de comandos: camadas, cotas, hachura,
blocos, snap a objetos, DXF, PDF em escala e PNG. Salva em `.pmini` (texto legível, v3; abre v1 e v2).

## A janela
Três barras de ícones (arquivo e propriedades; desenho e modificar; comandos novos e espessura), a área de desenho, a **linha de
comandos** (Tab completa, setas recuperam, Enter repete, Esc cancela; `AYUDA comando` explica um) e a barra de estado com **GRADE F7,
ORTO F8, SNAP F9, POLAR F10, OSNAP F3, RASTREIO e ESPESSURA**.

## Comandos (nomes em espanhol, inglês e apelidos)
- **Desenho:** LINEA/LINE, PLINEA, RECTANG, POLIGONO, CIRCULO, ARCO, PUNTO, TEXTO, SOMBREADO/HATCH, **ELIPSE** (centro; `Eje`; `Arco`),
  **SPLINE**, **TEXTOM**, **DIRECTRIZ**, **NUBEREV**, **ARANDELA**, **XLINEA** e **RAYO** (retas infinitas, cortadas à vista).
- **Blocos:** **BLOQUE** nome, ponto base e objetos (nome existente = redefine); **INSERTA** (`Escala`, `Giro`, `Reflejo`);
  **BLOQUEEDIT** copia o conteúdo para o desenho; **BLOQUES** lista e apaga; EXPLOTA decompõe uma inserção.
- **Cotas:** COTALIN, COTAHOR, COTAVER, COTAALI, COTARAD, COTADIAM, COTAANG, **COTACONT**, **COTABASE**, **COTACOORD**, COTAESTILO.
  As cotas são **associativas**: acompanham o objeto ao mover, girar, escalar ou esticar (também pelos grips).
  `COTALIBRE`/`COTALIGA` por cota; `COTAASOC` liga ou desliga em geral.
- **Modificar:** BORRAR, MOVER, COPIAR, GIRAR, ESCALA, SIMETRIA, EQUIDIST, RECORTA, ALARGA, EMPALME (agora também linha com arco ou
  círculo), CHAFLAN, EXPLOTA, MATRIZ, IGUALAPROP e os novos **ESTIRA**, **PARTE**, **PARTEP**, **UNIR**, **LONGITUD**, **ALINEAR**,
  **DIVIDE**, **GRADUA**, **INVERTIR**, **ORDENAR**.
- **Seleção:** `Todo` (`T`), `Ultimo`, `Previo`, `Invertir` e filtros `Capa nome`, `Tipo nome`, `Color n`. **SELECRAPIDA**, **SELECCIONAR**,
  **AISLAR** e **FINAISLAR**.
- **Consulta:** DIST, **AREA** (`Sumar`/`Restar`), **ID**, LISTA, **MEDIRGEOM**.
- **Vista e auxílios:** ZOOM (`Extension`, `Ventana`, `Previo`, `Centro`, `Escala`, `Objeto`), PAN, **VISTA**, REFENT (inclui **inserção,
  nó, extensão, paralelo**), **RASTREO**, **UNIDADES**, **GROSOR**, **LTESCALA**, CAPA (`Congelar`, `Descongelar`, `Grosor`).

## Hachura
Linhas, sólido, cruzado, tijolo, ANSI31 a ANSI37 e degradê, com ângulo e escala (`Espaciado`).

## Opções e modelos
**Arquivo > Opciones** (ou `OPCIONES`): cores da área, tamanho da cruz, da mira e dos grips, autosave, modelo inicial e passo da grade.
Ficam em `/home/.config/planomini` com os arquivos recentes. **PLANTILLA A4|A3** cria uma folha paisagem com moldura, legenda e as
camadas Contorno, Ejes, Ocultas, Cotas, Texto e Marco.

## Arquivos
`.pmini` v3, **DXF** (escrito em R12: elipse e spline viram polilinhas, retas infinitas cortadas, cotas explodidas; lê ELLIPSE, SPLINE,
XLINE, RAY, LEADER, BLOCK e INSERT), **PDF** em escala com legenda e **PNG**. Não há DWG.
