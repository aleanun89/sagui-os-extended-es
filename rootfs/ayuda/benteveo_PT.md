<!-- categoria: Juegos y aplicaciones; orden: 33; titulo: Benteveo -->
# Benteveo: leitor de notícias

O **Benteveo** (`/apps/bin/benteveo`, em **Iniciar > Internet**) é um leitor de notícias simples: baixa **feeds RSS 2.0, RSS 1.0 (RDF) e Atom** e os mostra como texto, sem anúncios e sem HTML.
O nome vem do pássaro *Pitangus sulphuratus* («bem-te-vi»), o que anuncia tudo aos gritos.

    benteveo                          abre a janela
    benteveo --fuentes                lista as fontes (id, não lidas/total, nome e endereço)
    benteveo --anadir URL [NOME]      adiciona uma fonte (se o endereço for uma página web, procura o feed dela)
    benteveo --actualizar [ID]        baixa uma fonte ou todas
    benteveo --articulos ID           lista os artigos; benteveo --leer ID N escreve um
    benteveo --marcar ID N|todos [no] marca como lido (ou não lido, com «no»)
    benteveo --importar F.opml        importa uma lista OPML; --exportar F.opml a guarda
    benteveo --ayuda                  todos os comandos

## Começar

O Benteveo **não traz nenhuma fonte**: você escolhe o que lê. Clique em **Adicionar fonte** (Ctrl+N) e digite o endereço de um feed (`https://.../feed.xml`) ou de uma página web: no caso de uma página,
o Benteveo procura o feed que ela declara (`<link rel="alternate" type="application/rss+xml">`). Você também pode **importar uma lista OPML** (Arquivo > Importar OPML) exportada de outro leitor.
Muitos projetos de software livre publicam um feed de notícias ou de versões; procure no site deles (em geral há um ícone laranja de RSS).

## A janela

- **Esquerda: as fontes**, com o número de artigos **não lidos** (um «!» vermelho marca uma fonte cujo último download falhou).
- **Alto à direita: os artigos** da fonte escolhida, os mais recentes primeiro, com a data na sua hora local; um quadradinho verde marca os **não lidos**.
- **Embaixo à direita: o texto** do artigo (sem HTML: parágrafos e listas são mantidos; scripts, estilos e imagens são descartados), com título, data, fonte e link.
- **Barra de estado:** o que está fazendo (baixando 2 de 5...), os erros e a atualização automática.

Escolher um artigo o marca como lido. Os downloads rodam em segundo plano: dá para continuar lendo. Os últimos 100 artigos de cada fonte ficam em `/home/.config/benteveo`, então **dá para lê-los sem conexão**.

## Teclado

| Tecla | Ação |
|---|---|
| Tab | muda de zona (fontes, artigos, texto) |
| Setas, PgUp, PgDn | movem pela lista da zona ativa |
| Enter | abre o artigo no navegador (Cipó, ou NetSurf se não houver) |
| Espaço | próximo artigo não lido (passa à próxima fonte se preciso) |
| M | marca o artigo como lido ou não lido |
| Ctrl+L | marca tudo como lido na fonte |
| F5 / F6 | atualiza a fonte escolhida / todas |
| F2 / Del | renomeia / remove a fonte |
| Ctrl+N, Ctrl+O, Ctrl+S | adicionar fonte, importar OPML, exportar OPML |
| Ctrl+Q | sair |

## Atualização automática

O menu **Atualização automática** define de quanto em quanto tempo todas as fontes são atualizadas com a janela aberta: nunca (o padrão), a cada 15 ou 30 minutos, a cada hora ou a cada 3 horas.
O Benteveo não fica em segundo plano: ao fechar a janela, ele não volta a se conectar.

## Erros

O Benteveo diz o que aconteceu: **sem conexão**, **certificado inválido** (no HTTPS os certificados são verificados), **404**, **acesso negado**, **erro do servidor**, **redirecionamentos demais**,
**não é um feed RSS nem Atom** ou **resposta vazia**. Uma fonte que falha mantém seus artigos guardados.

## Detalhes

- Formatos de data: RFC 822 e ISO 8601. Aceita gzip, respostas em pedaços e redirecionamentos (até 8); limite de 4 MB por feed.
- O texto aparece em Latin-1: o que ele não tem (aspas curvas, travessões, o sinal do euro) é trocado por algo parecido e os emojis são omitidos.
- Dados guardados: `fuentes`, `ajustes` e `fNN.cache` em `/home/.config/benteveo`. Se o `/home` não for persistente, eles se perdem ao desligar.
