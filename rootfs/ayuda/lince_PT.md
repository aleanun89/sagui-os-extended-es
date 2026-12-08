<!-- categoria: Juegos y aplicaciones; orden: 32; titulo: Lince -->
# Lince: seus repositórios do GitHub

O **Lince** (`/apps/bin/lince`, em **Iniciar > Internet**) mostra de relance o estado dos seus repositórios do GitHub: um **ícone na bandeja** com o semáforo do CI (verde: ok; âmbar: em andamento; vermelho: falha) e o número de issues e PRs abertos, um **widget** na área de trabalho e uma **janela** com, por repositório, issues, PRs, execuções de CI (Actions), versões, commits recentes e o mapa de atividade.

**É opcional e vem desabilitado.** Habilite em **Configurações > Área de trabalho > Lince**, onde outra caixa decide se inicia com a sessão. Desabilitado, não inicia, não usa a rede e não aparece na bandeja nem na área de trabalho.

    lince --habilitar | --deshabilitar    o mesmo que a caixa das Configurações
    lince --ventana                       abre a janela (Ajustes: token, repositórios, pasta das cópias, widget)
    lince --refrescar                     atualiza agora; lince --estado mostra o que está guardado
    lince --repos añadir torvalds/linux   fixa um repositório (quitar o solta)
    echo TOKEN | lince --token            guarda o token no chaveiro

## Conta e rede

Usa a API REST do GitHub por HTTPS (com verificação de certificados). O **token** é pessoal e **somente leitura**; fica cifrado no chaveiro (`dav llavero abrir` se estiver fechado), nunca em claro. Sem token funciona com o limite baixo da API para repositórios públicos. Respeita a cota da API e mostra quanto resta. O último que viu fica num cache (SQLite): abre na hora e sem rede.

## Cópias locais

Se você tem o repositório na pasta de cópias (por padrão `/home/proyectos/NOME`), vê-se a sua branch e quantos arquivos têm mudanças (com o `git` do SaguiOS). **Cópia local** abre no Arquivos ou, se não existir, clona.
