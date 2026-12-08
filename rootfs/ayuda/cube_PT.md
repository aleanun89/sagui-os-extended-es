# Cube

**Cube** (Iniciar > Jogos > Cube) e um classico jogo de tiro em primeira pessoa de Wouter van Oortmerssen (2005), com um
motor minusculo e partidas em rede. O SaguiOS o desenha com o SaguiGL (OpenGL ES 1.1, por software ou pela GPU). O codigo
tem licenca zlib.

## Dados

O sistema traz um **pacote livre** (um mapa de teste, "libre1", com texturas e sons de Aardappel, o autor). Para jogar com os
mapas, modelos e musica do jogo original e preciso por os dados dele: ao compilar, `tools/cube_datos.sh` baixa o pacote
oficial de 2005 para `input_share/games/Cube` (uso proprio, nao se publica), ou copie a pasta do jogo (com `data/` e
`packages/`) para `/jogos/Cube`. Esses dados sao de muitos autores com licencas proprias, por isso nao vem com o sistema
(`docs/cube.md`).

Se você não tem os dados do jogo original, o botão **«Baixar os dados originais do jogo»** (aparece na primeira vez que o Cube abre
com só o pacote livre; depois, à mão em Iniciar > Jogos > «Cube: baixar os dados originais», ou com `cube --descargar`) os baixa do site original: o pacote de agosto de 2005 do SourceForge
(`https://sourceforge.net/projects/cube/files/cube/2005_08_29/cube_2005_08_29_unix.tar.gz/download`, site do jogo
https://cubeengine.com/, uns 29 MB). Esses dados são dos seus autores, com condições próprias (muitos só permitem uso não comercial) e
não são distribuídos com o SaguiOS: são baixados para uso próprio. A soma SHA-256 é conferida antes de instalar em `/jogos/Cube`; se algo
falhar, ou se você cancelar, nada fica pela metade.

## Controles

Setas ou WASD: andar. Mouse: olhar. Clique esquerdo (ou F no pacote livre): atirar. Clique direito ou Espaco: pular. Roda ou 1
a 4: arma. Tab: placar. **Esc: menu.** A tecla a esquerda do 1 abre o console (por exemplo `/map metl3`). F12: captura. E: modo
de edicao do mapa. Ctrl+Alt solta o mouse.

## Em um terminal

`cube` (janela 640x480), `cube --pantalla-completa`, `cube --datos /jogos/Cube`, `cube -w800 -h600`, `cube -d` (servidor
dedicado: os outros se conectam pela rede local pelo menu "multijogador").
