<!-- categoria: Juegos y aplicaciones; orden: 34; titulo: Coruja (calculadora avançada) -->
# Coruja: calculadora avançada de resolução de problemas

**Coruja** (`/apps/bin/coruja`, em **Iniciar > Acessórios > Coruja (calculadora avanzada)**) resolve equações, sistemas de equações, integrais, derivadas, equações diferenciais e regressões, e desenha
funções. A sintaxe lembra a do **Scilab**, mas é muito mais simples e pequena. A Calculadora de sempre continua no lugar para as contas rápidas; a Coruja serve quando o problema tem incógnitas, matrizes ou curvas.

    coruja              console interativo (help, quit)
    coruja -g           a janela (abas Console, Resolver e Gráfico)
    coruja teste.sce    executa um script
    coruja -e "roots([1 -3 2])"   executa um comando e continua (sem arquivo, termina)

**O manual completo está em espanhol** (os nomes das funções e os exemplos são os mesmos em todos os idiomas); abra-o com o botão **Ajuda (F1)** da janela ou com `ayuda coruja`:
[Primeros pasos](coruja-primeros-pasos.md), [Resolver](coruja-resolver.md), [Gráficos](coruja-graficos.md), [Funciones](coruja-funciones.md), [Ejemplos](coruja-ejemplos.md) e [Referencia](coruja-referencia.md).

## Em dois minutos

    2+3*4                       números reais e complexos: sqrt(-4), (1+2*%i)*(3-%i), %pi, %e
    A = [2 1; 1 3]              matrizes; intervalos 1:0.5:3; A'  .*  ./  .^  A\b  A(2,:)  A($)
    x = A\[3;5]                 sistema linear
    roots([1 -6 11 -6])         raízes de um polinômio (coeficientes do maior grau ao menor)
    fsolve(1, "x^3-2*x-5")      equação f(x) = 0 a partir de um valor inicial
    intg(0, %pi, "sin(x)")      integral definida
    ode(1, 0, 0:0.5:2, "-2*y")  equação diferencial y' = f(t, y)
    fplot("sin(x)/x", [-10 10]) desenha uma função

No console, `help nome` explica qualquer função. Na janela: **Console** (histórico, completar com Tab, lista de variáveis), **Resolver** (um assistente guiado para dez tipos de problema, com o método usado e os
comandos equivalentes) e **Gráfico** (zoom com a roda do mouse, arrastar para mover, duplo clique para ajustar, Salvar PNG).
