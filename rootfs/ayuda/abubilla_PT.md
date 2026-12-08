<!-- categoria: Juegos y aplicaciones; orden: 31; titulo: Abubilla -->
# Abubilla: mensagens

O **Abubilla** (`/apps/bin/abubilla`, em **Iniciar > Internet**) é o aplicativo de mensagens do SaguiOS. Nesta primeira fase fala **Matrix**
(a rede aberta de chat: o seu próprio servidor, matrix.org ou o da sua organização; com as pontes do servidor você chega também a outros serviços). O XMPP virá depois.

    abubilla                          abre a janela
    abubilla --iniciar-sesion SERVIDOR USUARIO [--cacert F]   inicia a sessão sem janela (a senha vem da entrada padrão)
    abubilla --cerrar-sesion          encerra a sessão e apaga o token
    abubilla --consola                a mesma conta sem janela, com os mesmos comandos (/ayuda)

## Iniciar a sessão

Digite o **servidor** (`matrix.org`, `https://chat.exemplo.org` ou `@seu_usuario:exemplo.org`), o seu **usuário** e a sua **senha**. O Abubilla encontra o servidor de verdade por
`/.well-known/matrix/client`, confere o certificado HTTPS e entra. **A senha não é salva**: apenas o *token* de acesso, criptografado no seu chaveiro (`~/.config/llavero`,
o mesmo das unidades de rede). Se o chaveiro estiver fechado, abra-o com `dav llavero abrir`.

## A janela

- **Esquerda**: suas salas e conversas diretas, a mais recente em cima, com as mensagens **não lidas** entre parênteses (`?` é um convite; `#` uma sala criptografada). Botões **Entrar...**, **Criar sala**, **Sair da sala** e **Encerrar sessão**.
- **Centro**: a conversa. Clique em uma imagem para vê-la (miniatura) e em um arquivo para abri-lo; o botão direito sobre uma mensagem oferece *Responder*, *Copiar*, *Ver ou abrir* e *Salvar*.
- **Embaixo**: a caixa de texto (Enter envia, Shift+Enter outra linha). `**negrito**`, `*itálico*` e `` `código` `` são enviados formatados. **Anexar** envia uma imagem ou um arquivo.
- **Ctrl+Baixo / Ctrl+Cima** trocam de sala. **Esc** fecha a imagem ou cancela a resposta.

## Estilo Messenger

A janela principal é a **lista de contatos**: no alto a sua imagem (a inicial em um quadrado colorido), o seu nome, o seu **estado** (clique para escolher Disponível, Ausente, Ocupado ou Invisível) e a sua **mensagem pessoal** (digite e tecle Enter). Abaixo, a busca e os contatos e salas
agrupados em **Favoritos, Conectados, Desconectados e Grupos**, cada um com seu estado colorido, sua mensagem pessoal e suas mensagens não lidas. O **clique duplo** abre a conversa; o botão direito oferece *Abrir*, *Favorita* e *Sair*. Na conversa, **Emoticons** abre o seletor,
**N** e **C** aplicam negrito e itálico, **Zumbido** sacode a janela do outro (no Matrix é uma mensagem especial que outros clientes veem como «¡zumbido!») e **Favorita** marca a sala (etiqueta `m.favourite`). O botão direito no cabeçalho muda o **tema de cor**.
Comandos: `/estado disponible|ausente|ocupado|invisible [mensagem]`, `/favorita`, `/zumbido`. No Matrix, o estado é a sua *presença* (Ocupado aparece como Ausente: o Matrix só tem três valores) e a mensagem pessoal é o seu `status_msg`.

## Comandos

`/salas`, `/sala N`, `/unirse #alias:servidor` (ou sem nada, para aceitar um convite), `/crear nome`, `/salir`, `/subir caminho`, `/ver N`, `/abrir N`, `/guardar N [caminho]`, `/r N [texto]` (responder),
`/yo texto` e `/cerrar-sesion`. `N` conta as mensagens a partir do fim (1 = a última).

## Avisos e bandeja

Quando chega uma mensagem em uma sala que você não está olhando, o Abubilla mostra um **aviso do sistema** e toca o som da ação **«mensagem»** (o canto de uma poupa; dá para escolher, silenciar ou
trocar em *Configuração > Sons do sistema*). Enquanto o Abubilla está aberto, a **bandeja** mostra um balão com o número de mensagens não lidas; clique nele para voltar à janela.
A caixa **Abrir ao iniciar a sessão** o abre sozinho ao entrar.

## Salas criptografadas

As salas criptografadas de ponta a ponta aparecem como tal, com o aviso «a criptografia ainda não está disponível no Abubilla»: não podem ser lidas nem escritas (o Abubilla **nunca** envia texto puro a uma sala criptografada).
A criptografia virá em uma fase posterior.

## Créditos

O som de aviso é um trecho do canto da poupa (*Upupa epops*) de «Abubilla.ogg», de **Sternanita3**, licença **CC BY-SA 4.0**
(<https://commons.wikimedia.org/wiki/File:Abubilla.ogg>), modificado (cortado, filtrado e normalizado).
