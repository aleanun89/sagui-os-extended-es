<!-- categoria: Juegos y aplicaciones; orden: 29; titulo: Luanti -->
# Luanti

**Luanti** (antes Minetest; Iniciar > Jogos > Ação e aventura > Luanti) é um motor livre de jogos de blocos: um mundo
feito de cubos que se podem tirar e colocar, com um jogo dentro que define as regras. É a versão 5.18.1 (LGPL 2.1), com os textos no idioma do sistema (português ou espanhol; inglês nos outros),
desenhada com o OpenGL ES 2.0 do SaguiGL (pela GPU se o computador tiver, senão pela CPU).

Por enquanto só vem nas imagens de desenvolvimento, com dois jogos: **VoxeLibre** (o padrão; sobrevivência e construção,
livre: código GPL 3, texturas e música Creative Commons) e **Development Test** (`devtest`), o de testes do próprio Luanti.
O VoxeLibre pede mais: com 512 MB de RAM ou sem GPU fica no limite (ver «Desempenho»).

## Começar

1. No menu principal, aba **Iniciar Jogo**, clique em **Novo**, digite um nome para o mundo e clique em **Criar**.
2. Escolha o mundo e clique em **Jogar**. Na primeira vez leva alguns segundos para gerar o terreno.
3. Ao sair (Esc > Sair para o menu, ou fechando a janela) o mundo é salvo em `/root/.minetest/worlds/`.

## Controles

W, A, S, D: andar. Mouse: olhar (dentro do mundo o mouse fica capturado; Ctrl+Alt o solta). Espaço: pular. Shift:
agachar. Clique esquerdo: quebrar um bloco. Clique direito: colocar o bloco que está na mão. Roda ou 1 a 8: escolher
objeto. I: inventário. T: chat. F12: captura (em `/root/.minetest/screenshots/`). Esc: menu.

## Desempenho

Sem GPU, o desenho vai pela CPU e é lento: por isso o mundo é desenhado com metade da resolução (a interface, inteira) e
com distância de visão curta. Se o computador tiver uma GPU com aceleração no SaguiOS, em `/root/.minetest/minetest.conf`
dá para pôr `undersampling = 1` (resolução inteira) e aumentar `viewing_range`.

Para medir e enviar os resultados: `sh /apps/luanti/medir.sh` no Terminal (as instruções estão no começo do script; o
resultado fica em `/root/luanti-medidas.txt`).

## Jogar em rede

O Luanti traz o seu servidor: `luanti --server --gameid mineclone2 --world /root/.minetest/worlds/servidor --port 30000`
abre-o na rede local, e os outros entram por **Jogar Online** com o endereço do computador e a porta 30000. A lista de
servidores públicos da Internet e a loja de conteúdos (ContentDB) não estão nesta versão.

## O que falta

Sombras dinâmicas (pedem OpenGL ES 3) e a lista de servidores da Internet. O som usa um OpenAL simples: sem eco nem efeito Doppler.
