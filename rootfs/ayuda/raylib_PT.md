# raylib

**raylib** (Iniciar > Programação > "raylib: exemplos") é uma biblioteca de C para fazer jogos e ferramentas gráficas (janela,
figuras, texturas, texto, modelos 3D, shaders e som) de Ramon Santamaria e colaboradores, com licença zlib. O SaguiOS traz a
versão 5.5 com uma plataforma própria (janela, teclado, mouse, tela cheia e área de transferência do SaguiOS) e desenha com o
OpenGL ES 2.0 da SaguiGL, por software ou pela GPU; o som sai pela placa de som.

## Os exemplos

O lançador abre uma lista com os exemplos oficiais da raylib, sem alterações: janela básica, figuras 2D, câmera 2D, teclado e
mouse, janela redimensionável, texturas e texto, câmera 3D em primeira pessoa, formas e malhas 3D, um shader de iluminação e
outro de Eratóstenes, instanciamento de malhas, som (WAV, OGG e MP3) e o **raygui** (controles de interface, também zlib).
Cada um é um programa em `/apps/bin` chamado `rl_<exemplo>` (por exemplo `rl_core_basic_window`) e carrega seus recursos de
`/apps/raylib/resources`. **Esc** fecha o exemplo; **F11** alterna a tela cheia.

## Controles

Os de cada exemplo (leia na janela dele). Nos de câmera 3D: W, A, S, D, setas ou mouse para olhar; o mouse fica capturado
(Ctrl+Alt solta).

## Programando com raylib

Os fontes da biblioteca e dos exemplos estão em `userland/terceros/raylib`. Um programa novo se compila como os outros: com
`raylib.mk`, ligando `libraylib.a`, a SaguiGL 2.0 e a libsagui. Ainda não há: controles de jogo e telas de toque. Mais dados e
licenças: `docs/decisoes.md` (D639) e `docs/terceros.md`.

## Ferramentas feitas com raylib

**rFXGen** (Iniciar > Multimídia > "rFXGen (efeitos sonoros)", zlib) gera efeitos sonoros para jogos: escolha um tipo (moeda, tiro, explosão...), mexa nos controles e aperte para ouvir. Salva e abre na sua pasta pessoal; a janela do nome do arquivo é uma caixa de texto do raygui.
