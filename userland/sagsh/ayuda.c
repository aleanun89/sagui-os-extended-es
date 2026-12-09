// SPDX-License-Identifier: GPL-3.0-only
/* ayuda.c - la tabla de órdenes de SaguiOS (nombre, alias en español y descripción) y la orden
 * «ayuda» (D385; antes «ajuda», del SaguiOS original en portugués). La tabla sirve también para el
 * Tab y para traducir los alias (listar -> ls, buscar -> grep...). Los alias en portugués de antes
 * (procurar, conta, limpar, ajuda...) siguen funcionando, sin salir en las listas: ver antigos[]. */
#include "sagsh.h"

const comando_t comandos[] = {
    /* Archivos y carpetas */
    { "ls", "listar", false, false, "lista archivos", "ls [-1ahlRrSt] [-d] [ruta...]", "Muestra archivos y carpetas ordenados por nombre. -l permisos, dueño, grupo, fecha y tamaño; -a también los ocultos (.nombre); -h tamaños legibles; -R recursivo; -t por fecha; -S por tamaño; -r invierte; -d la carpeta en sí; -1 un nombre por línea (automático si la salida va a un pipe: ls | grep x)."  },
    { "cd", "entrar", true, false, "entra en carpeta", "cd <carpeta>", "Cambia la carpeta actual. \"cd ..\" sube una; \"cd\" solo va a la raíz."  },
    { "pwd", "donde", true, false, "muestra carpeta", "pwd", "Muestra en qué carpeta estás."  },
    { "cat", "ver", false, false, "muestra archivo", "cat [-nbsET] [archivo...]", "Muestra el contenido de los archivos. Sin archivo, o con \"-\", muestra lo que llegue por la entrada. -n numera las líneas; -b solo las no vacías; -s junta líneas vacías; -E marca el final con $; -T muestra tabuladores como ^I."  },
    { "cp", "copiar", false, false, "copia archivo", "cp [-rinvf] origen... destino", "Copia archivos. Si el destino es una carpeta, copia dentro de ella (admite varios orígenes). -r copia carpetas enteras; -i pregunta antes de sobrescribir; -n no sobrescribe; -v explica; -f sin preguntar."  },
    { "mv", "mover", false, false, "mueve o renombra", "mv [-ivnf] origen... destino", "Mueve o renombra archivos y carpetas (varios orígenes si el destino es una carpeta). -i pregunta antes de sobrescribir; -n no sobrescribe; -v explica; -f sin preguntar."  },
    { "rm", "borrar", false, false, "borra archivo", "rm [-rfiv] [-d] <archivo...>", "Borra archivos. -r borra carpetas con todo su contenido; -f no se queja si no existe ni pregunta; -i pregunta cada vez; -v explica; -d borra carpetas vacías. En /usb pregunta siempre (salvo -f)."  },
    { "mkdir", "crear-carpeta", false, false, "crea carpeta", "mkdir [-pv] <carpeta...>", "Crea carpetas. -p crea también las intermedias y no falla si ya existe; -v explica."  },
    { "rmdir", "borrar-carpeta", false, false, "borra carp. vacía", "rmdir [-pv] <carpeta...>", "Borra carpetas vacías. -p borra también los padres que queden vacíos; -v explica."  },
    { "touch", "tocar", false, false, "crea archivo vacío", "touch [-c] archivo...", "Crea los archivos que no existan (vacíos) e intenta actualizar la fecha de los que existen. -c no crea."  },
    { "tree", "arbol", false, false, "árbol de carpetas", "tree [-ad] [-L N] [carpeta...]", "Muestra carpetas y archivos como un árbol (-a ocultos, -d solo carpetas, -L N profundidad)."  },
    { "find", "encontrar", false, false, "busca archivos", "find [ruta...] [-name P] [-type f|d] ...", "Recorre carpetas y muestra lo que cumple las condiciones: -name/-iname PATRÓN, -path, -type f|d, -size [+-]N[ckM], -empty, -maxdepth/-mindepth N, ! (negar). Acciones: -print, -print0, -delete, -exec ORDEN {} ;."  },
    { "which", "cual", false, false, "dónde está", "which [-a] orden...", "Muestra la ruta del programa que se ejecutaría para un nombre (busca en PATH). Para comandos internos usa type."  },
    { "file", NULL, false, false, "tipo de archivo", "file [-b] archivo...", "Dice de qué tipo es un archivo mirando su contenido: ELF, PNG, JPEG, GIF, PDF, ZIP, gzip, tar, MP3, WAV, FLAC, SQLite, guiones, texto ASCII/UTF-8/ISO-8859, datos..."  },
    { "stat", "estado", false, false, "datos de archivo", "stat archivo...", "Muestra tipo, tamaño y fechas (modificado, creado, acceso) de un archivo o carpeta."  },
    { "realpath", NULL, false, false, "ruta absoluta", "realpath [-e] ruta...", "Escribe la ruta absoluta sin . ni .. ; -e exige que exista. No hay enlaces simbólicos que resolver."  },
    { "basename", NULL, false, false, "nombre sin ruta", "basename RUTA [SUFIJO]", "Quita la carpeta (y un sufijo) de una ruta: basename /a/b.txt .txt -> b."  },
    { "dirname", NULL, false, false, "carpeta de ruta", "dirname RUTA...", "Quita el último componente de una ruta: dirname /a/b.txt -> /a."  },
    { "mktemp", NULL, false, false, "archivo temporal", "mktemp [-d] [-u] [-p CARPETA] [PLANTILLA]", "Crea un archivo (o carpeta con -d) temporal con nombre único y escribe su ruta. PLANTILLA acaba en XXXXXX (por defecto /tmp/tmp.XXXXXXXXXX)."  },
    { "truncate", NULL, false, false, "cambia el tamaño", "truncate -s TAMAÑO archivo...", "Corta o agranda (con ceros) un archivo: truncate -s 1M f; -s +4K crece, -s -100 reduce. -c no crea el archivo."  },
    { "du", "espacio", false, false, "espacio usado", "du [-ahscb] [-d N] [ruta...]", "Muestra cuánto ocupa cada carpeta (KB). -h legible; -s solo el total; -a también archivos; -c añade total general; -b bytes; -d N profundidad."  },
    { "df", NULL, false, false, "espacio libre", "df [-h] [carpeta...]", "Muestra el tamaño, lo usado y lo libre de cada sistema de archivos montado (-h: tamaños legibles)."  },
    { "less", "paginar", false, false, "pagina texto", "less [-n LÍNEAS] [archivo...]", "Muestra un texto página a página. Espacio/f siguiente, b anterior, Intro/j una línea, k anterior, g/G principio/final, /texto busca, n siguiente, q sale. Sin archivo pagina la entrada (ls /bin | less)."  },
    { "more", NULL, false, false, "pagina texto", "more [archivo...]", "Igual que less."  },
    { "chmod", NULL, false, false, "cambia permisos", "chmod [-R] MODO archivo...", "Cambia los permisos (rwx de dueño, grupo y otros) de archivos y carpetas: en octal (755, 644, 1777) o con letras (u+x, go-w, a=r, +t). Solo el dueño o root. En FAT32 los da el montaje (uid=, gid=, umask=)."  },
    { "chown", NULL, false, false, "cambia el dueño", "chown [-R] DUEÑO[:GRUPO] archivo...", "Cambia el dueño (solo root: admin chown ...) y el grupo de archivos y carpetas."  },
    { "chgrp", NULL, false, false, "cambia el grupo", "chgrp [-R] GRUPO archivo...", "Cambia el grupo de archivos y carpetas (root, o el dueño a su propio grupo)."  },
    { "umask", NULL, true, false, "máscara al crear", "umask [MÁSCARA]", "Muestra o cambia (en octal) los permisos que se quitan a lo que se crea: con 022 los archivos nacen rw-r--r-- y las carpetas rwxr-xr-x. La heredan los programas que lanza el shell."  },
    /* Texto */
    { "echo", "eco", true, false, "escribe un texto", "echo [-n] [-e] <texto>", "Escribe el texto (-n: sin salto de línea; -e: entiende \\n y \\t). Con \"> archivo\" lo guarda en un archivo."  },
    { "wc", "contar", false, false, "cuenta líneas", "wc [-lwcmL] [archivo...]", "Cuenta líneas, palabras y bytes de archivos o de la entrada (ej.: ls bin | conta). Sin opciones y con un solo origen: \"N líneas, N palabras, N letras\"; con opciones o varios archivos: columnas y línea total."  },
    { "head", "cabeza", false, false, "primeras líneas", "head [-n N] [-c N] [archivo...]", "Muestra las primeras N líneas (10 por defecto) o N bytes (-c) de archivos o de la entrada (ej.: ls | head -3). Con varios archivos pone una cabecera."  },
    { "tail", "cola", false, false, "últimas líneas", "tail [-n N] [-c N] [-f] [archivo...]", "Muestra las últimas N líneas (10 por defecto) o N bytes (-c); -n +N desde la línea N; -f sigue el archivo mientras crece (Ctrl+C sale)."  },
    { "grep", "buscar", false, false, "busca texto", "grep [-ivnclrEFwxoq] PATRÓN [archivo...]", "Muestra las líneas que coinciden con un patrón (expresión regular: . * + ? | ( ) [abc] ^ $ \\w \\b). -i ignora mayúsculas; -v las que no coinciden; -n con número de línea; -c cuenta; -l nombres de archivo; -r recursivo; -E extendida; -F literal; -w palabra; -x línea entera; -o solo lo que coincide; -A/-B/-C N contexto; -m N máximo."  },
    { "sort", "ordenar", false, false, "ordena líneas", "sort [-rnufbc] [-k N] [-t C] [-o F] [archivo...]", "Ordena las líneas. -r inverso; -n numérico; -u sin repetidas; -f sin mayúsculas; -k N por el campo N (-k2nr); -t C separador; -o F escribe en F; -c comprueba."  },
    { "uniq", "unico", false, false, "quita repetidas", "uniq [-cdui] [entrada [salida]]", "Quita (o cuenta) las líneas repetidas consecutivas: úsalo tras sort (sort | uniq -c). -c cuenta; -d solo repetidas; -u solo únicas; -i sin mayúsculas."  },
    { "cut", "cortar", false, false, "corta columnas", "cut -f LISTA [-d C] [-s] | cut -c LISTA", "Extrae campos (-f, separador -d, por defecto tabulador) o columnas (-c) de cada línea. LISTA: 1,3-5,7-."  },
    { "tee", NULL, false, false, "copia a archivo", "tee [-a] [archivo...]", "Copia la entrada a la salida y a archivos (ls | tee lista.txt | wc -l). -a añade al final."  },
    { "seq", "secuencia", false, false, "secuencia números", "seq [-s SEP] [-w] [PRIMERO [PASO]] ÚLTIMO", "Escribe una secuencia de enteros (seq 5; seq 2 10; seq 10 -2 0). -s separador; -w rellena con ceros."  },
    { "sed", NULL, false, false, "editor de flujo", "sed [-nEr] [-i[SUF]] [-e G]... [-f A] [GUION] [archivo...]", "Edita texto línea a línea: sed 's/viejo/nuevo/g' a.txt; sed -n '2,4p'; sed '/x/d'; sed -i 's/a/b/' f. Direcciones: N, $, /regex/, N,M, N,/re/, ! para negar. Órdenes: s (banderas g, i, p, N), d, p, q, =, a, i, c. En el reemplazo, & es lo encontrado. -n sin impresión automática; -E extendidas; -i en el sitio (-i.bak guarda copia). No hay referencias \\1."  },
    { "tr", NULL, false, false, "cambia caracteres", "tr [-cds] CONJUNTO1 [CONJUNTO2]", "Traduce, borra o aprieta caracteres de la entrada: tr a-z A-Z; tr -d '\\r'; tr -s ' '; tr -cd '[:alnum:]'. Conjuntos: abc, a-z, \\n \\t \\NNN, [:alpha:] [:digit:] [:lower:] [:upper:] [:space:] [:punct:]. -d borra, -s junta repetidos, -c complementa el conjunto 1."  },
    { "nl", NULL, false, false, "numera líneas", "nl [-b a|t|n] [-n ln|rn|rz] [-w N] [-s SEP] [-v N] [-i N] [archivo...]", "Numera las líneas (por defecto solo las no vacías, -b a todas). -n alineación del número, -w ancho, -s separador, -v primer número, -i incremento."  },
    { "rev", NULL, false, false, "invierte líneas", "rev [archivo...]", "Escribe cada línea al revés: echo hola | rev -> aloh."  },
    { "tac", NULL, false, false, "líneas al revés", "tac [archivo...]", "Escribe las líneas de la última a la primera."  },
    { "fold", NULL, false, false, "parte líneas", "fold [-s] [-w ANCHO] [archivo...]", "Parte las líneas largas a ANCHO columnas (80). -s parte por el último espacio."  },
    { "expand", NULL, false, false, "tab a espacios", "expand [-t N] [archivo...]", "Cambia los tabuladores por espacios hasta la siguiente columna múltiplo de N (8)."  },
    { "paste", NULL, false, false, "junta archivos", "paste [-s] [-d LISTA] archivo...", "Junta las líneas de varios archivos lado a lado, separadas por tabulador (-d otro separador). -s: cada archivo en una línea."  },
    { "comm", NULL, false, false, "compara ordenados", "comm [-123] archivo1 archivo2", "Compara dos archivos ordenados y escribe tres columnas: solo en el 1, solo en el 2 y comunes. -1 -2 -3 ocultan columnas (comm -12 = las comunes)."  },
    { "cmp", NULL, false, false, "compara bytes", "cmp [-sl] archivo1 archivo2", "Dice en qué byte y línea difieren dos archivos (sin salida si son iguales). -s silencioso; -l lista todas las diferencias. Código 0 iguales, 1 distintos."  },
    { "diff", "diferencia", false, false, "compara archivos", "diff [-uqib] archivo1 archivo2", "Compara dos archivos línea a línea (formato normal; -u unificado; -q solo dice si difieren; -i sin mayúsculas; -b sin espacios)."  },
    { "column", NULL, false, false, "formato columnas", "column [-t] [-s SEP] [-o SEP] [-c ANCHO] [archivo...]", "Con -t alinea en tabla los campos de cada línea (-s separadores de entrada, -o de salida). Sin -t reparte las líneas en columnas para llenar el ancho."  },
    { "split", NULL, false, false, "parte un archivo", "split [-l N | -b N] [-d] [archivo [PREFIJO]]", "Corta un archivo en trozos PREFIJOaa, PREFIJOab... de N líneas (-l, 1000 por defecto) o N bytes (-b, admite K y M). -d: sufijos numéricos."  },
    { "od", "hexdump", false, false, "volcado de datos", "od [-A d|o|x|n] [-t TIPO] [-bcdoxC] [-v] [-j N] [-N N] [-w N] [archivo]", "Vuelca un archivo en octal, hex o caracteres: od -c f; od -A x -t x1 f. -C da el formato de hexdump -C (dirección, hex y texto). -t o1 x2 d4 u1 c; -j salta bytes; -N limita; -v no resume líneas repetidas con *."  },
    { "xxd", NULL, false, false, "volcado hex", "xxd [-l N] [-s N] [-p] [-r] [archivo]", "Volcado hexadecimal con texto (xxd f); -p solo hex, -l limita, -s salta; -r reconstruye los bytes desde un volcado (xxd f | xxd -r)."  },
    { "base64", NULL, false, false, "codifica base64", "base64 [-d] [-i] [-w COLUMNAS] [archivo]", "Codifica un archivo o la entrada en Base64 (líneas de 76 columnas; -w 0 una sola). -d decodifica; -i ignora caracteres ajenos."  },
    { "md5sum", NULL, false, false, "resumen MD5", "md5sum [-c] [archivo...]", "Escribe el resumen MD5 de cada archivo como en Linux; -c comprueba una lista. Sirve para confirmar descargas; no es seguro contra manipulaciones."  },
    { "sha1sum", NULL, false, false, "resumen SHA-1", "sha1sum [-c] [archivo...]", "Escribe el resumen SHA-1 de cada archivo como en Linux; -c comprueba una lista. Para algo más seguro: sha256sum."  },
    { "sha256sum", NULL, false, false, "resumen SHA-256", "sha256sum [archivo...]", "Calcula el resumen SHA-256 de archivos (o de la entrada) para comprobar descargas."  },
    { "expr", NULL, false, false, "evalúa expresión", "expr EXPRESIÓN", "Evalúa con enteros y texto: expr 2 + 3; expr 7 \\* 6; expr length hola; expr substr hola 2 2; expr abc : 'a.'. Cada operador va como argumento aparte (\\* \\( \\) con barra)."  },
    { "bc", NULL, false, false, "calculadora", "bc [-l] [-s N] [-e EXPR]... [archivo...]", "Calculadora: echo \"scale=2; 10/3\" | bc. + - * / % ^, paréntesis, variables a-z, scale (0-6), sqrt(x). Punto fijo de 6 decimales."  },
    { "cal", NULL, false, false, "calendario", "cal [-s] [[MES] AÑO]", "Muestra el mes actual, un mes (cal 12 2026 o cal marzo 2027) o un año entero (cal 2027). La semana empieza el lunes; -s el domingo."  },
    { "xargs", NULL, false, false, "órdenes con lista", "xargs [-n N] [-I M] [-0] [-t] [orden]", "Ejecuta una orden con las palabras que llegan por la entrada (find . -name x | xargs rm). -n N por tandas; -I M una vez por línea; -0 separado por bytes 0; -t muestra la orden."  },
    { "yes", "si", false, false, "repite un texto", "yes [texto]", "Repite un texto (por defecto y) hasta Ctrl+C o hasta que el pipe se cierre (yes | head -3)."  },
    /* Procesos y sistema */
    { "ps", "procesos", false, false, "lista procesos", "ps [-e] [-u] [-n] [-p PID] [-s|-c] [nombre]", "Muestra los procesos: PID, padre, estado, memoria y CPU. -u solo los de usuario; -p PID o un nombre filtran; -s ordena por memoria; -c por CPU; -n sin cabecera."  },
    { "kill", "matar", true, false, "termina proceso", "kill [-SEÑAL] <pid | %trabajo>... | kill -l", "Termina un proceso por su número (mira ps) o un trabajo (%1, mira jobs). SaguiOS no tiene señales: TERM, KILL, INT, HUP y QUIT hacen lo mismo (terminar); -0 solo comprueba que existe; -l lista las señales."  },
    { "htop", NULL, false, false, "monitor interactivo", "htop [-d DÉCIMAS] [-u USUARIO] [-t] [-C] [-s COLUMNA]", "Monitor de procesos a pantalla completa: barras de CPU por núcleo, memoria y swap, lista de procesos con árbol (F5), hilos (H), ordenar (F6, P/M/T o clic en la cabecera), buscar (F3), filtrar (F4), nice (F7/F8), matar (F9), usuario (u), configuración (F2, se guarda en ~/.config/htoprc), ayuda (F1) y ratón. F10 o q sale. Teclas: docs/htop.md."  },
    { "top", NULL, false, false, "procesos en vivo", "top [-d SEG] [-n VECES] [-b] [-o cpu|mem]", "Muestra en el terminal, cada pocos segundos, CPU, memoria y los procesos que más CPU gastan; Ctrl+C sale. -b por lotes (sin limpiar), -n pantallas. Vista gráfica: tareas."  },
    { "time", NULL, false, false, "mide una orden", "time ORDEN [argumentos...]", "Ejecuta una orden y escribe el tiempo real que tardó. Solo programas, no comandos internos del shell."  },
    { "timeout", NULL, false, false, "limita el tiempo", "timeout DURACIÓN ORDEN [argumentos...]", "Ejecuta una orden y la termina si pasa de la duración (5, 2.5, 30s, 2m, 1h). Código 124 si se agotó el tiempo."  },
    { "watch", NULL, false, false, "repite una orden", "watch [-n SEG] [-t] [-c VECES] ORDEN [argumentos...]", "Ejecuta la orden cada SEG segundos (2) limpiando la pantalla; Ctrl+C sale. -t sin cabecera; -c N se detiene tras N veces."  },
    { "sleep", "dormir", false, false, "espera", "sleep SEGUNDOS[s|m|h]", "Espera ese tiempo (admite decimales: sleep 0.5)."  },
    { "servicio", NULL, false, false, "servicios", "servicio listar | estado [NOMBRE] | iniciar|parar|reiniciar NOMBRE | activar|desactivar NOMBRE | registro NOMBRE [-n N] | recargar", "Maneja los programas en segundo plano (servicios) que vigila el supervisor (D216): listar con su estado, PID y reinicios; iniciar, parar (se le cierra la entrada y, si no termina, se mata) y reiniciar; activar/desactivar el arranque automático; ver las últimas líneas de su registro; recargar las definiciones (/etc/servicios y /home/.config/servicios, archivos .conf). Registro del supervisor: /logs/servicios.log (o /tmp). También en el Administrador de tareas, pestaña Servicios."  },
    { "servicios", NULL, false, false, "supervisor", "servicios", "El supervisor de servicios: lo lanza el sistema al arrancar y lo vuelve a lanzar si muere. Arranca los servicios con arrancar=si cuando están listas sus dependencias (espera=red,/home,otro), los reinicia con espera creciente si mueren (reiniciar=siempre|fallo|no; tras 5 fallos seguidos, «fallido») y los para en orden al apagar. Se maneja con servicio."  },
    { "cron", NULL, false, false, "tareas programadas", "cron [proximas | --proxima \"m h d M s\" [DESDE [N]]]", "El servicio que ejecuta las tareas de /etc/crontab y /home/.config/crontab a su hora (zona del sistema): 5 campos (minuto hora día mes día_semana) con * , - / o @reboot, @hourly, @daily, @weekly, @monthly, @yearly. Un @daily que no se ejecutó porque el PC estaba apagado se ejecuta al arrancar (con /home persistente; !@daily no). \"cron proximas\" lista cuándo toca cada tarea. Registros: /logs/cron.log y /logs/cron-salida.log (o /tmp)."  },
    { "crontab", NULL, false, false, "tabla de cron", "crontab -l | -e | -r | ARCHIVO | - | --comprobar ARCHIVO", "La tabla de tareas programadas del usuario (/home/.config/crontab). -l la muestra; -e la edita con el Editor (o $EDITOR; sin escritorio, un editor de líneas) y la comprueba antes de guardar; -r la borra; con un archivo (o - para la entrada) la reemplaza. Nunca instala una tabla con errores."  },
    { "id", NULL, false, false, "identidad", "id [-u] [-g] [-n]", "Muestra el usuario y el grupo (el sistema no tiene cuentas: usa USER o «sagui», uid 0)."  },
    { "whoami", "quien", false, false, "usuario actual", "whoami", "Muestra el usuario (variable USER o \"sagui\": el sistema no tiene cuentas)."  },
    { "uname", NULL, false, false, "nombre del sistema", "uname [-asnrvmo]", "Muestra el nombre y la versión del sistema (SaguiOS, versión, i686)."  },
    { "hostname", NULL, false, false, "nombre de máquina", "hostname", "Muestra el nombre de la máquina (variable HOSTNAME o \"sagui\")."  },
    { "uptime", "encendido", false, false, "tiempo encendido", "uptime [-p]", "Muestra la hora, cuánto lleva encendido el sistema y cuántos procesos hay."  },
    { "free", "libre", false, false, "memoria libre", "free [-b|-k|-m|-h]", "Muestra la memoria total, usada y libre (KB por defecto)."  },
    { "mem", NULL, false, false, "memoria", "mem", "Muestra la memoria total, usada y libre."  },
    { "nproc", NULL, false, false, "cuántas CPU", "nproc [--all]", "Escribe el número de procesadores que usa el sistema."  },
    { "lscpu", NULL, false, false, "datos de la CPU", "lscpu", "Muestra fabricante, modelo, familia, CPU lógicas, hilos por núcleo, MHz y flags de instrucciones con el formato de lscpu de Linux. Más detalle: infopc -t cpu."  },
    { "lspci", NULL, false, false, "lista PCI", "lspci [-n] [-v]", "Lista los dispositivos PCI: bus:dispositivo.función, clase, fabricante e identificadores. -n solo números; -v añade IRQ. Con nombres de dispositivo y driver: infopc -t pci."  },
    { "dmesg", NULL, false, false, "log del kernel", "dmesg [-n LÍNEAS] [BÚSQUEDA]", "Muestra el final del registro del kernel; -n N las últimas N líneas; con texto, solo las líneas que lo contienen (dmesg usb)."  },
    { "data", "fecha", false, false, "fecha y hora", "date [-u] [-d @segundos] [+formato]", "Muestra la fecha y la hora local con la abreviatura de la zona (CET, CEST...). -u: en UTC. +formato: %Y %m %d %H %M %S %Z %z %a %A %b %B %j %s %F %T. La variable TZ cambia la zona solo para ese programa (TZ=America/Sao_Paulo date)."  },
    { "ntp", NULL, false, false, "pone en hora (SNTP)", "ntp [--rtc] [-n] [servidor[:puerto]]", "Pregunta la hora a un servidor NTP (por defecto pool.ntp.org) y ajusta el reloj del sistema; --rtc también el reloj del PC; -n solo muestra la diferencia."  },
    { "zona", NULL, false, false, "zona horaria", "zona [lista [filtro] | ZONA | --tz REGLA | --rtc utc|local|auto | --formato 24|12 | --ajustar 'AAAA-MM-DD HH:MM:SS' | --ventana]", "Sin argumentos muestra la zona, la hora local y UTC, el próximo cambio de horario y cómo guarda la hora el reloj del PC. \"zona Europe/Madrid\" cambia la zona; --rtc local si el PC tiene Windows (guarda la hora local); --ajustar pone en hora el sistema y el reloj del PC; --ventana abre \"Fecha y hora\". Se guarda en /home/.zona si /home es persistente; si no, solo en RAM."  },
    { "env", NULL, false, false, "muestra entorno", "env [-i] [-u N] [N=valor...] [orden [args]]", "Sin argumentos muestra las variables de entorno; \"env NOMBRE\" el valor de una; \"env VAR=valor orden\" ejecuta la orden con esa variable; -i parte de un entorno vacío; -u quita una variable."  },
    { "infopc", NULL, false, false, "información PC", "infopc [-t [cpu|memoria|placa|pci|video|sistema|benchmark|rendimiento|gpu]] | infopc --bench-gpu | infopc --informe [archivo]", "Muestra CPU (con temperatura y frecuencias), memoria, placa/BIOS (SMBIOS), PCI, vídeo y sistema; en el escritorio abre una ventana, con -t lo imprime aquí. La pestaña Benchmark ejecuta SaguiMark. --informe escribe un informe de compatibilidad (.txt con CPU, sensores, memoria, PCI con su driver, modos VESA, discos, USB, ACPI, el último SaguiMark y el log del kernel) en /home, /usb o /tmp, para enviarlo (docs/compatibilidad.md). La pestaña GPU (tecla 9) da los datos de la tarjeta y mide el 2D por la GPU y por software (botón Medir; en el terminal, infopc --bench-gpu; se guarda en /home/saguimark-gpu-AAAAMMDD-HHMM.txt)."  },
    { "sobre", NULL, false, false, "acerca de SaguiOS", "sobre", "Versión y créditos de SaguiOS-Extended."  },
    { "pantalla", NULL, false, false, "resolución pantalla", "pantalla [ANCHOxALTO] [--guardar] | pantalla auto | pantalla --ventana", "Sin argumentos lista los modos de vídeo (32, 24, 16 o 15 bits), la resolución actual y si hay write-combining. Con ANCHOxALTO cambia en caliente (QEMU/Bochs/VirtualBox) o, si no se puede, al reiniciar; --guardar lo deja para los próximos arranques (no desde un CD: es de solo lectura); auto vuelve a la elección automática. --ventana abre la ventana \"Pantalla\"."  },
    { "teclado", NULL, false, false, "distribución teclado", "teclado [distribución | --lista | --atajo A B | --repeticion R V]", "Muestra o cambia la distribución del teclado: una de diez (es por defecto, abnt2, la, pt, us, us-intl, uk, fr, de, it; `teclado --lista`), el atajo Alt+Mayús entre dos y la repetición."  },
    { "frecuencia", NULL, false, false, "frecuencia de la CPU", "frecuencia [rendimiento|ahorro|demanda] [--limite N] [--desactivar|--activar] [--por-nucleo|--paquete] [--guardar] [-c [-n N]]", "Controla la frecuencia de la CPU eligiendo entre los P-states que declaró la BIOS (AMD 10h en adelante, Intel EIST desde Nehalem; nunca toca tensiones). rendimiento (de serie) = el más rápido; ahorro = el más lento; demanda = sube con carga. Límite de seguridad de 79 °C: al llegar baja al más lento hasta 72 °C; --limite lo baja (nunca lo sube). Sin lectura de temperatura no pasa del estado de la BIOS. --desactivar deja la CPU como la dejó la BIOS; --guardar escribe /home/.frecuencia (desactivar=si para arrancar sin el driver). Con varias CPU (--smp) cada una escribe su propio registro y muestra su estado; --por-nucleo (de serie) decide cada núcleo físico por su carga, --paquete pone a todas el estado de la más cargada."  },
    { "sensores", NULL, false, false, "monitor de hardware", "sensores [-c [-n N]]", "Temperatura de la CPU, frecuencia real (APERF/MPERF), nominal, multiplicador, P-states, tensión pedida (VID), turbo y microcódigo. Solo lee: lo que la máquina no tiene (en una máquina virtual, casi todo) sale como «no disponible». -c: una línea por segundo hasta Ctrl+C."  },
    { "temp", NULL, false, false, "temperatura CPU", "temp [-c [-n N]]", "La temperatura de la CPU en una línea (-c: cada segundo hasta Ctrl+C)."  },
    { "simd", NULL, false, false, "prueba FPU/MMX/SSE", "simd [estres <n> <vueltas> | excecao]", "Comprueba la FPU x87, MMX, SSE y SSE2 (solo lo que la CPU tiene); \"estres\" verifica que el kernel guarda los registros XMM de cada proceso."  },
    { "acel2d", NULL, false, false, "2D por la GPU", "acel2d [probar | apagar | encender]", "Sin argumentos dice qué acelerador 2D usa el escritorio (o por qué la CPU), si la tarjeta está confirmada o va por autoprueba, y si el vigilante lo apagó. probar repite la autoprueba completa y mide. apagar lo apaga ya (todo pasa a la CPU) y encender lo vuelve a elegir y probar, para comprobar sin regrabar. Si una orden de la GPU tarda más de unos ms, el vigilante lo apaga solo el resto de la sesión (línea [ACEL2D] apagado en el log)."  },
    { "gpu3d", NULL, false, false, "3D por la GPU", "gpu3d [probar [--detalle] [--ver [s]] [--guardar] | apagar | encender [anillo]]", "Sin argumentos dice si SaguiGL puede dibujar por la GPU (driver, tarjeta, quién tiene el motor) o por qué va por software. probar enciende el driver si hace falta, repite la autoprueba (limpiar, color, Z, mezcla, textura...) y mide triángulos y relleno; con --detalle deja los registros de la GPU en el log ([GPU3D]) y lo que dejó en el destino tras cada etapa (sentinelas a1b2c3 y 5a5a5a5a). Con --ver enseña en una ventana lo que dibujó la tarjeta en cada etapa (una tecla: la siguiente; Esc: terminar; sin teclado sigue sola a los s segundos, 5); sin escritorio o con --guardar, en /home/gpu3d-etapaN.bmp. Para depurar, /sistema/conf/gpu3d-<driver>.conf (inicio|dibujo REG VALOR, solo los registros que admite el driver). apagar deja SaguiGL por software y encender lo vuelve a probar (anillo: las órdenes en el anillo en vez de por lotes). Si la GPU no responde, el vigilante lo apaga solo. Para comparar con el software: sgldemo -g."  },
    { "saguimark", NULL, false, false, "benchmark", "saguimark [--rapido | --preciso] [--solo grupos | --sin-2d] [--no-guardar]", "Mide enteros, FPU x87, SIMD (SSE2), memoria y gráficos 2D con pruebas verificadas y da una puntuación (1000 = referencia; por ahora provisional, QEMU/KVM). Grupos de --solo: enteros, fpu, simd, memoria, 2d, sistema. El grupo 2d abre una ventana de 128x128 en la esquina de abajo a la izquierda y pinta líneas, rectángulos y bloques, también hasta la pantalla (sin escritorio sale n/d y el total, parcial; --sin-2d no lo ejecuta). Las puntuaciones de versiones distintas (ahora la 2) no se comparan. Guarda el resultado en /home/saguimark-AAAAMMDD-HHMM.txt (o /tmp) y lo compara con /lib/saguimark/referencias.txt. También en la pestaña Benchmark de infopc."  },
    { "sgldemo", NULL, false, false, "cubo 3D (SaguiGL)", "sgldemo [-t cuadros] [-z 16|32] [-c escena]", "Cubo de colores girando con SaguiGL (OpenGL ES 1.1 por software, mejora 054 v5) y contador de fps; Esc cierra. Con -t N dibuja N cuadros en memoria y da los fps y la suma del último; -c escribe la suma de una escena fija (triangulo, cubo, zcruzado). Necesita SSE2."  },
    { "arranque", NULL, false, false, "probar un kernel", "arranque [estado] | arranque probar KERNEL.BIN [RAMDISK] | arranque confirmar [--forzar] | arranque cancelar | arranque original | arranque etapa2 ESTAGIO2.BIN", "Como root (admin arranque ...). Hay tres kernels: el original (el de la imagen), el último bueno y el en prueba. «probar» copia un kernel (y un ramdisk) a la ranura de prueba del disco de arranque y lo arranca UNA vez en el siguiente reinicio, aunque haya un último bueno: la etapa 2 borra la marca antes de cargarlo, así que si se cuelga, el reinicio siguiente vuelve al último bueno (o al original si no hay). «confirmar» (con la prueba arrancada) lo deja como último bueno; «cancelar» quita la prueba (vuelve el último bueno); «original» quita también el último bueno (vuelve el de la imagen); «estado» muestra los tres (tamaños, sumas, sha256) y con cuál arrancó; «etapa2» pone otra etapa 2 (hace falta una que sepa del último bueno). Solo por BIOS (D392)."  },
    { "actualizar-arranque", NULL, false, false, "cambiar el kernel por SSH", "actualizar-arranque [--si] [--reiniciar] [--sin-ramdisk] FICHERO | actualizar-arranque --comprobar FICHERO | actualizar-arranque --volver [--si] [--reiniciar] | actualizar-arranque --estado", "Como root. Pone en el disco de arranque la zona de arranque (cabecera, etapa 2, kernel y ramdisk) de una imagen nueva sin volver a grabarlo: FICHERO es el extracto de tools/extraer_arranque.py (unos MB) o la propia imagen .img (menos de 2 GB). Se niega si la tabla de particiones no es la del disco, si lo nuevo no cabe en sitio libre de la partición de SaguiOS o si el kernel no es de la versión de la raíz (arrancaría en el modo rescate). Escribe lo nuevo en sitio libre y la cabecera la última, en un sector: un corte antes deja el disco como estaba. Antes guarda la zona actual en /home/actualizar-arranque (o SAGUI-CONF): «--volver» la vuelve a poner. --si no pregunta (por SSH), --reiniciar reinicia al acabar, --sin-ramdisk solo cambia el kernel, --comprobar no escribe nada. Desde el PC: tools/actualizar_remoto.sh MAQUINA IMAGEN (D492)."  },
    { "radios", NULL, false, false, "radios Wi-Fi/Bluetooth", "radios [estado | wifi si|no | bluetooth si|no | wwan si|no | wmi]", "En los portátiles HP (WMI de ACPI, imagen con --uacpi): qué radios hay, si están encendidas y si las bloquea el botón inalámbrico; «wifi si» la enciende y «wifi no» la apaga (igual bluetooth y wwan). En estos HP la tarjeta Wi-Fi desaparece del PCI con la radio apagada: al encenderla, si aparece, hay que reiniciar para usarla (la BIOS recuerda la radio). «wmi» lista los bloques WMI (GUID) de cualquier fabricante. El botón inalámbrico y las teclas del panel avisan en pantalla; las de volumen y silencio cambian el volumen del sistema (D405)."  },
    { "tablasacpi", NULL, false, false, "volcar tablas ACPI", "tablasacpi [carpeta]", "Escribe las tablas ACPI de la máquina (DSDT, SSDT, FACP...) en la carpeta (por defecto /home/acpi) como FIRMA-N.dat con un indice.txt, para estudiar su AML en otro equipo. Solo lee. Pueden llevar el número de serie del equipo (D405)."  },
    /* Energía */
    { "reiniciar", NULL, true, false, "reinicia el PC", "reiniciar [auto|acpi|teclado|cf9|triple]", "Reinicia el ordenador: para los servicios, graba los discos, para los procesadores y los drivers y prueba en orden el registro de reinicio del ACPI, el teclado (8042), el registro 0xCF9 del chipset y el triple fallo (D450). Con un método, empieza por ese (para saber cuál funciona en una máquina); si no reinicia, sigue con los demás."  },
    { "apagar-pc", NULL, true, false, "apaga el PC", "apagar-pc", "Guarda lo pendiente en discos y pendrives y apaga el ordenador por ACPI. Si no se puede, dice «Ya puedes apagar el ordenador» (D113)."  },
    { "acpi", NULL, true, false, "apagado y botón", "acpi [desactivar|activar]", "Muestra si el apagado por ACPI está disponible (valores S5) y si se atiende el botón de encendido. \"acpi desactivar\" deja de usar el ACPI hasta reiniciar: apagar-pc solo avisará."  },
    { "bateria", NULL, true, false, "batería del portátil", "bateria [-v]", "Muestra la carga de la batería, si está cargando o descargando, el tiempo que queda, la capacidad y el cargador, leídos del ACPI (D192). -v añade los ciclos, los niveles de aviso de la BIOS y el estado del intérprete ACPI. Sin batería lo dice y termina con 1."  },
    { "energia", NULL, false, false, "salvapantallas, bloqueo y batería", "energia [estado | recargar | probar [N] | actividad | nomolestar SEG | simular SEG | bateria PCT [enchufada]|sin|real]", "Energía y pantalla (D422): estado de la inactividad, del salvapantallas, del bloqueo y de la batería; recargar relee /etc/energia.conf (lo guarda Configuración > Energía y pantalla); probar muestra ya un salvapantallas. simular y bateria (administrador) son para las pruebas. Ver /ayuda/energia.md."  },
    { "brillo", NULL, false, false, "brillo de la pantalla", "brillo [0-100 | + | - | +N | -N]", "Muestra o cambia el brillo de la pantalla del portátil por ACPI (D403): ACPI Video (_BCL/_BCM), Fujitsu o Toshiba. Un número pone ese porcentaje (el nivel más cercano); + y - suben o bajan un nivel, como las teclas Fn. Hace falta la imagen con --uacpi."  },
    { "portatil", NULL, false, false, "funciones del portátil", "portatil [radio | accion NOMBRE | tablas [ARCHIVO] | notificar DESTINO VALOR]", "Sin argumentos dice qué funciones del portátil encontró el ACPI (D403): brillo, ACPI Video, Fujitsu (FUJ02B1/FUJ02E3), Toshiba (teclas, ventilador, interruptor de la radio), el modo avión y los últimos avisos de las teclas. radio enciende o apaga la radio (modo avión: el Wi-Fi se desconecta). accion hace volumen+, volumen-, silencio, brillo+, brillo-, radio o pantalla. tablas (root) escribe las tablas ACPI en el formato de acpidump, para mandar el volcado de una máquina."  },
    /* Discos y USB */
    { "discos", NULL, false, false, "lista pendrives", "discos", "Muestra los pendrives conectados, su formato y si están montados."  },
    { "montar", NULL, false, false, "monta el pendrive", "montar [usb0]", "Monta el pendrive FAT32 en /usb."  },
    { "desmontar", NULL, false, false, "expulsa pendrive", "desmontar [usb0]", "Guarda todo lo pendiente y libera el pendrive para poder retirarlo."  },
    { "mount", NULL, false, false, "monta discos", "mount [-t tipo] [-o ro|rw] <disp> <carpeta>", "Sin argumentos lista lo montado; si no, monta una partición FAT32/exFAT/ext2/ext4, un XFS de Linux (siempre en solo lectura) o un CD/DVD (iso9660, udf; discos internos: solo lectura salvo -o rw). Ver /etc/fstab."  },
    { "umount", NULL, false, false, "desmonta discos", "umount <carpeta|disp>", "Guarda lo pendiente y desmonta."  },
    { "reparar", "fsck", false, false, "repara un ext2", "reparar [-n|-y] [--copia ARCHIVO] <partición>", "Repara un ext2 que quedó mal tras un corte o un cuelgue (D397): mapas y contadores, punteros fuera del volumen, bloques que usan dos archivos (cada uno se queda una copia), carpetas rotas, archivos sin carpeta (a /lost+found) y enlaces. -n solo dice qué haría; sin -n pregunta antes de escribir (-y no pregunta). Guarda antes una copia de lo que cambia (reparar --deshacer COPIA <partición>). La partición no puede estar montada con escritura: si está de solo lectura, se desmonta, se repara y se vuelve a montar con escritura. Ver /ayuda/reparar.md."  },
    { "eject", NULL, false, false, "expulsa el CD/DVD", "eject [-t] [cd0|/cd]", "Desmonta el CD/DVD y abre la bandeja; -t la cierra. Un CD o DVD de datos (ISO 9660 o UDF) que se mete se monta solo en /cd (D233)."  },
    { "usb", "lsusb", false, false, "diagnóstico USB", "usb", "Muestra los controladores USB 2.0, los puertos y los dispositivos."  },
    /* Red */
    { "ifconfig", "ip", false, false, "tarjetas de red", "ifconfig [-a] | ifconfig [IFAZ] <ip>/<bits> gw <puerta> [dns <ip>] | ifconfig [IFAZ] dhcp|down|up|metric N | ifconfig route", "Muestra las interfaces de red (eth0, eth1, wlan0: MAC, IP, máscara, puerta de enlace, DNS, paquetes) y el bucle local lo (127.0.0.1); -a añade conexiones y caché ARP. Con una dirección, la fija a mano; down/up desactiva o activa la interfaz; metric N cambia la prioridad de su ruta por defecto (menor = preferida); route enseña la tabla de rutas. Sin IFAZ, la de la ruta por defecto."  },
    { "dhcp", NULL, false, false, "pide IP por DHCP", "dhcp", "Pide una dirección IP al servidor DHCP de la red (el arranque ya lo hace solo)."  },
    { "wifi", NULL, false, false, "Wi-Fi (pincho USB)", "wifi [estado | buscar | conectar <SSID> [clave] | desconectar | recordadas | olvidar <SSID>]", "Wi-Fi con el pincho USB Realtek RTL8188EU: busca redes (SSID, canal, señal y seguridad), se conecta a redes abiertas o WPA2-PSK (wlan0, con DHCP) y las recuerda en /home/.config/wifi.conf (la clave se guarda como PMK, no en claro); el sistema se vuelve a conectar solo."  },
    { "ping", NULL, false, false, "prueba la red", "ping [-c veces] [-s bytes] <host>", "Manda ecos ICMP y muestra el tiempo de ida y vuelta (ej.: ping -c 3 10.0.2.2)."  },
    { "nslookup", "host", false, false, "consulta el DNS", "nslookup <nombre> [servidor[:puerto]]", "Pregunta al DNS la dirección IPv4 de un nombre."  },
    { "curl", NULL, false, false, "HTTP y HTTPS", "curl [-o archivo] [-O] [-I] [-v] [-L] [-f] [-k] [--cacert ca.pem] http[s]://host[:puerto]/ruta", "Descarga una página o archivo por HTTP o HTTPS (TLS 1.2/1.3). -v muestra la conexión y el certificado; -k (--inseguro) no comprueba el certificado; --cacert usa solo las raíces de ese archivo."  },
    { "git", NULL, false, false, "control de versiones", "git [-C carpeta] init|clone|fetch|pull|push|status|add|commit|log|diff|branch|checkout|remote|config ...", "Git propio de SaguiOS (sobre libgit2, D400): repositorios locales y remotos por HTTPS (TLS de SaguiOS, con el almacén de certificados) y por SSH (lanza /bin/ssh con la clave de /home/.ssh). clone URL [carpeta]; commit -m \"texto\" (sin editor); status en formato corto (XY ruta); diff [--cached] [--stat]; pull hace avance rápido o fusión sin conflictos; push [-u] [remoto [rama]]. Identidad: git config --global user.name y user.email. HTTPS con usuario: GIT_USERNAME y GIT_PASSWORD o se pregunta. Ver ayuda git."  },
    { "speedtest", NULL, false, false, "velocidad de Internet", "speedtest [--simple|--json|--csv] [--list] [--server ID] [--exclude ID] [--no-download] [--no-upload] [--single] [--bytes] [--secure] [--timeout S]", "Mide el ping, la bajada y la subida con speedtest.net (reescritura de speedtest-cli, con varias conexiones a la vez). --list muestra los servidores por distancia; --server ID elige uno; --single usa una sola conexión; --secure usa HTTPS."  },
    { "wget", NULL, false, false, "baja a archivo", "wget [-O archivo] [-q] [-k] [--cacert ca.pem] http[s]://host[:puerto]/ruta", "Descarga un archivo por HTTP o HTTPS con barra de progreso y lo guarda con el nombre de la dirección (o el de -O). Sigue redirecciones."  },
    { "nc", NULL, false, false, "conexión TCP", "nc <host> <puerto> | nc -l <puerto>", "Netcat básico: conecta (o espera una conexión) y manda la entrada; muestra lo que llega."  },
    { "awk", NULL, false, false, "procesa texto por columnas", "awk [-F sep] [-v var=valor] 'programa' | -f guion.awk [fichero...]", "The One True AWK de Kernighan (D440): recorre las líneas de los ficheros o de la entrada, las parte en campos ($1, $2...) y ejecuta patrón { acción }. BEGIN y END, arreglos asociativos, printf, sub/gsub/split/match con expresiones regulares, getline, pipes (\"orden\" | getline, print | \"orden\") y system. Ejemplo: awk '{ s += $2 } END { printf \"%.2f\\n\", s }' ventas.txt. Ejemplos en /ejemplos/awk; manual en /ayuda/awk.md."  },
    { "lua", NULL, false, false, "lenguaje Lua 5.4", "lua [-e código] [-i] [-l módulo] [guion.lua [argumentos]]", "Intérprete de Lua 5.4.9 (D440, /apps/bin/lua): guiones, -e código, y sin argumentos el modo interactivo. Trae string, table, math, utf8, coroutine, io (con io.popen), os (con os.execute) y require de ./?.lua y /apps/lua/share/lua/5.4. luac compila a código de bytes; liblua.a y las cabeceras (/apps/tcc) sirven para incrustar Lua en un programa de C con tcc. Ejemplos en /apps/lua/ejemplos; manual en /ayuda/lua.md."  },
    { "escaner", NULL, false, false, "escáner de red", "escaner [-sn] [-Pn] [-p LISTA|--top-ports N|-F] [-sV] [-T1..4] [-oN fichero] [-v] objetivo...", "Escáner de red propio: descubre equipos (-sn) y busca puertos TCP abiertos por conexión, en paralelo y con plazo por puerto; -sV lee el rótulo del servicio. Objetivos: IP, nombre, rango 192.168.1.1-50 o red 192.168.1.0/24 (hasta /22). Escanea solo redes propias o con permiso. Ver /ayuda/escaner.md."  },
    { "sonidos", NULL, false, false, "sonidos del sistema", "sonidos [--listar | --tocar EVENTO [--max MS] | --vigilar | --activar | --desactivar | --esquema ID | --volumen N | --evento ID si|no]", "Sonidos del sistema (D421): arranque, apagado, reinicio, aviso, error, pregunta, USB y batería baja, con esquemas elegibles (saguios, kenney y, en imágenes privadas, otros). Apagados de serie; se activan aquí o en Configuración > Sonidos del sistema. Sin tarjeta de sonido no hacen nada. Ver /ayuda/sonidos.md."  },
    { "certificados", NULL, false, false, "raíces de HTTPS", "certificados [lista | ver ARCHIVO|N | añadir ARCHIVO.pem | quitar N | probar HOST[:PUERTO]]", "Gestiona los certificados raíz en los que confían curl, wget, Cipó y el ssl de python (/etc/ssl/certs). \"añadir\" (o \"anadir\") confía en una CA; \"probar\" conecta y explica la validación. Con /home persistente, los cambios se guardan."  },
    { "sshd", NULL, false, false, "servidor SSH", "sshd [-p PUERTO] | sshd --huella | sshd --claves", "Servidor SSH para entrar desde el PC por la red local y depurar (D250): ssh root@IP, ssh root@IP 'dmesg', scp y sftp, y túneles a los servicios de esta máquina (ssh -L 5900:localhost:5900 root@IP para el VNC, D253). Solo clave pública ssh-ed25519: la del PC (~/.ssh/id_ed25519.pub) va en una línea de /home/.ssh/authorized_keys; no hay contraseñas. Desactivado de serie: servicio activar sshd (arranca solo) o servicio iniciar sshd. --huella muestra la huella de la clave del servidor para compararla con la que enseña el cliente; --claves, las claves autorizadas. Opciones en /etc/ssh/sshd.conf (puerto, solo_red_local, exec_utf8, redirigir...); registro en /logs/sshd.log. Ver docs/ssh.md."  },
    { "vncd", NULL, false, false, "escritorio remoto VNC", "vncd [-p PUERTO] | vncd --clave [CONTRASEÑA]", "Servidor VNC (RFB 3.8) para ver y manejar la pantalla desde el PC con TightVNC, TigerVNC o vncviewer (mejora 097, D252). Desactivado de serie: vncd --clave fija la contraseña (8 caracteres) y servicio activar vncd (arranca solo) o servicio iniciar vncd. Por defecto solo acepta conexiones desde la propia máquina: desde el PC, ssh -L 5900:localhost:5900 root@IP y el cliente a localhost:5900; con escuchar=red-local en /etc/vnc/vncd.conf acepta también la red local. Codificaciones ZRLE, Hextile y Raw. Opciones: puerto, solo_ver, max_clientes, bloqueo_fallos, fps_max. Registro en /logs/vncd.log. Ver docs/vnc.md."  },
    { "vnc", NULL, false, true, "escritorio remoto", "vnc [-p PUERTO] [--solo-ver] [--pantalla-completa] [--color 8|16|32] [--calidad 0-9] [--clave-fichero F] [--uno-a-uno] host[:display]", "Ventana con el escritorio de un servidor VNC (otro SaguiOS con vncd, TightVNC, TigerVNC, x11vnc...): RFB 3.8, 3.7 y 3.3, con seguridad None y VNC Authentication (la contraseña se pide en la ventana, o --clave-fichero la lee de un fichero), y las codificaciones Tight (con zlib, filtros copy/palette/gradient y JPEG), ZRLE, Hextile, CopyRect y Raw, más el cursor remoto y los cambios de resolución. Teclado y ratón (con la rueda) pasan al servidor; --solo-ver solo mira. Si el escritorio remoto es mayor que la ventana se escala; el botón 1:1 lo enseña sin escalar y se desplaza acercando el puntero al borde; F11 es la pantalla completa del sistema. --color baja los bits por píxel para redes lentas; --calidad activa el JPEG de Tight. host:1 es el puerto 5901 (o host::5900). Si se corta, R o el botón Reconectar. Para entrar a un SaguiOS por un túnel: ssh -L 5900:localhost:5900 root@IP y vnc localhost. Ver docs/vnc.md."  },
    { "debug-app", NULL, false, false, "depuración remota", "debug-app | debug-app --texto [--puerto N] [--minutos 15-480] [--permitir LISTA] [--ip A.B.C.D] [--guardar]", "DEBUG-APP (D362): deja que otro equipo de la red local entre por SSH como administrador (root) durante un rato, con un código de un solo uso que se le dicta o se copia (en el PC: tools/depurar-remoto.py CÓDIGO ejecutar|recoger|shell|subir|bajar). Sin opciones abre la ventana (menú Inicio, Sistema); --texto lo hace en el terminal (como root: admin debug-app --texto) e Intro corta. Una sola conexión, caduca sola (2 h de serie), solo direcciones privadas de la lista (subred de serie). Registro en /home/.config/debug-app/debug-app.log. Ver docs/debug-app.md."  },
    { "bloqueo", NULL, false, false, "bloqueo de anuncios", "bloqueo [estado | activar | desactivar | actualizar | ultimos | permitir|bloquear|quitar|probar <dominio> | subdominios si|no | listas [agregar URL | quitar N]]", "Bloqueo de publicidad y rastreo por DNS, al estilo de Pi-hole: los dominios de las listas (formato hosts; por defecto StevenBlack, que se descarga con actualizar) responden 0.0.0.0 a todos los programas. Desactivado por defecto. Listas propias de permitidos y bloqueados; datos en /home/.config/bloqueo."  },
    { "dnsbloqueo", NULL, false, false, "DNS con bloqueo", "dnsbloqueo [-p PUERTO] [-r SERVIDOR[:PUERTO]] [-v]", "Servidor DNS (UDP 53) para los demás equipos de la red local con el filtro de bloqueo (bloqueo activar); el resto lo pregunta al DNS del DHCP. Se deja en segundo plano: dnsbloqueo &. Como servicio: /etc/servicios/dnsbloqueo.conf."  },
    { "ia", NULL, false, false, "chat con IA", "ia [opções] \"pergunta\"", "Pergunta a um servidor compatível com a API da OpenAI (um llama.cpp server, o Ollama, o LM Studio, o OpenRouter) e escreve a resposta a medida que chega (streaming). --modelos lista os modelos do servidor, --provar testa a conexão, --limite N corta a resposta depois de N pedaços (como o \"Detener\"). O endereço vem de IA_URL (ou de --url), o modelo de IA_MODELO e a chave de IA_CHAVE (ou de /home/.config/ia/chave)."  },
    /* Comprimir */
    { "tar", NULL, false, false, "empaqueta archivos", "tar -c|-x|-t [-v] [-z] [-f archivo] [-C carpeta] [ruta...]", "Crea (-c), extrae (-x) o lista (-t) archivos .tar; -z comprime con gzip al crear (al leer se detecta por el contenido); -C elige la carpeta base o de destino. Al extraer nunca sale de la carpeta de destino (las rutas con .. se rechazan). Ej.: tar -czf /usb/copia.tar.gz -C /home docs; tar -xf copia.tar.gz -C /tmp."  },
    { "gzip", NULL, false, false, "comprime con gzip", "gzip [-cdfkt] [-1..-9] [archivo...]", "Comprime cada archivo a archivo.gz y borra el original (-k lo conserva, -c escribe a la salida, -d descomprime, -t comprueba, -1 rápido ... -9 menor)."  },
    { "gunzip", NULL, false, false, "descomprime .gz", "gunzip [-cfkt] [archivo.gz...]", "Descomprime archivos gzip (= gzip -d). Acepta varios miembros seguidos y comprueba el CRC."  },
    { "zcat", NULL, false, false, "muestra un .gz", "zcat [archivo.gz...]", "Descomprime a la salida estándar (= gzip -dc)."  },
    { "zip", NULL, false, false, "crea un .zip", "zip [-r] [-q] [-0..-9] archivo.zip ruta...", "Crea un archivo .zip (deflate; -0 solo guarda). -r recorre las carpetas. Sin cifrado ni ZIP64. Si el .zip ya existe se reemplaza."  },
    { "unzip", NULL, false, false, "abre un .zip", "unzip [-l] [-t] [-o] [-q] [-d carpeta] archivo.zip [nombre...]", "Lista (-l), comprueba (-t) o extrae un .zip; -d elige la carpeta de destino, -o sobrescribe. Nunca extrae fuera del destino."  },
    /* Sonido */
    { "bip", NULL, false, false, "toca un bip", "bip [Hz [ms]] | bip escala", "Toca una nota en el altavoz del PC (por defecto: 880 Hz durante 200 ms)."  },
    { "volumen", NULL, false, false, "volumen del sonido", "volumen [0-100 | +N | -N | silencio | activar]", "Muestra o cambia el volumen general de la tarjeta de sonido; \"silencio\" lo calla sin olvidar el volumen y \"activar\" lo devuelve."  },
    { "musica", NULL, false, true, "reproductor de música", "musica [archivo | carpeta]...", "Abre el Reproductor de música (menú Inicio, «Música»): lista de reproducción, anterior/siguiente, reproducir/pausa/parar, barra de progreso con salto (clic o arrastrar), volumen y etiquetas. WAV, MP3 y FLAC. Teclas: espacio, flechas izquierda/derecha (-/+ 5 s), N, P, S, +/-. Doble clic en un .wav, .mp3, .flac u .ogg en Archivos lo abre."  },
    { "midi", NULL, false, true, "reproductor de MIDI", "midi [archivo | carpeta]...\n  midi --a-wav entrada.mid salida.wav | --medir archivo.mid... | --info archivo.mid", "Abre el Reproductor de MIDI (menú Inicio, «MIDI»): toca .mid, .midi y .kar sintetizándolos (General MIDI, 16 canales, percusión), con vista de los canales, letra karaoke y lista de la carpeta. Teclas: espacio, flechas (-/+ 5 s), N, P, S, +/-. Doble clic en un .mid en Archivos lo abre. Sin ventana: --a-wav escribe un WAV, --medir da la CPU de la síntesis."  },
    { "sintonia", NULL, false, true, "radio y música", "sintonia [archivo | carpeta | lista.m3u | lista.pls | http://emisora]...", "Sintonía, el reproductor de música de /apps (menú Inicio > Multimedia): ventana compacta con título que se desplaza, tiempo (clic: transcurrido o restante), visualizador de espectro (FFT) y osciloscopio (clic para cambiar), barra de posición (clic o arrastrar), volumen y balance, anterior/reproducir/pausa/parar/siguiente, aleatorio, repetir (lista o pista), modo mini, ecualizador de 5 bandas del sistema con preajustes y lista de reproducción (añadir archivos, carpetas, listas M3U/PLS y emisoras; quitar, subir, bajar, ordenar, buscar, guardar M3U/PLS) con duración y etiquetas (ID3 de MP3, comentarios Vorbis de FLAC). Radio por internet: flujos MP3 por HTTP o HTTPS con título de la canción (ICY). Teclas: Z anterior, X reproducir, C pausa, V parar, B siguiente, espacio, flechas -/+ 5 s, +/- volumen, S aleatorio, R repetir, E ecualizador, L lista, M mini, A añadir, O abrir, Supr quitar, / buscar, Ctrl+V pegar rutas. Recuerda la lista, el volumen y la posición; el tema (colores y disposición) está en /home/.config/sintonia/tema.conf."  },
    { "reproducir", NULL, false, false, "WAV, MP3 y FLAC", "reproducir [-v 0-100] archivo.wav|mp3|flac...\n  reproducir --volcar entrada salida.pcm | --medir archivo...", "Reproduce archivos de sonido por la tarjeta de sonido (AC'97 o Intel HDA): WAV PCM (8 o 16 bits, mono o estéreo, 4-96 kHz), WAV IMA ADPCM, MP3 (MPEG-1 y 2 Layer III, con etiquetas ID3 y VBR) y FLAC; el formato se reconoce por el contenido. Muestra formato, frecuencia, canales, duración y etiquetas. Varios programas pueden sonar a la vez; -v fija el volumen de este sonido. --volcar decodifica a PCM de 16 bits en un archivo y --medir decodifica sin sonido y mide la velocidad (pruebas)."  },
    { "sonido", NULL, false, false, "diagnóstico del sonido", "sonido [--codec | --tono]\n  sonido [-n] --gpio DATOS [MASCARA] | --pin NODO on|off | --eapd NODO on|off\n  sonido --auto on|off | --verbo NODO VERBO CARGA", "Muestra el códec HDA, el subsistema, el ajuste aplicado (D107), los GPIO y los pines encendidos; --codec vuelca todos los nodos (pines, conexiones, amplificadores, EAPD, sensores) para un informe; --tono toca graves, agudos, izquierda y derecha. Las demás opciones cambian GPIO, pines y EAPD a mano (en hexadecimal) hasta reiniciar y tocan el tono (-n: sin tono), para descubrir en un portátil qué enciende cada altavoz. --auto activa o quita el silencio de los altavoces con auriculares enchufados."  },
    { "ecualizador", NULL, false, false, "ecualizador 5 bandas", "ecualizador [plano | graves | voz | agudos | BANDA=DB ...]", "Ecualizador de todo el sonido del sistema: 60 Hz (graves), 250 Hz, 1k, 4k y 12k (agudos), cada banda de -12 a +12 dB en pasos de 1 dB. Preajustes: plano (sin filtro: el sonido sale idéntico), graves, voz y agudos. Ejemplos: \"ecualizador voz\", \"ecualizador 60=+3 1k=-2\" (cambia solo esas bandas). Sin argumentos muestra el estado. El ajuste se guarda en /home/.config/sagui.conf y se aplica al arrancar; también está en Configuración > Sonido. Para no saturar, el sistema baja solo la ganancia previa lo que suben las bandas."  },
    { "mandos", NULL, false, false, "mandos y joysticks", "mandos [--lista | --probar [N] [SEG] | --estado [N] | --detectar | --calibrar [SEG] | --calibracion [auto | VALORES]]", "Mandos y joysticks: USB (HID: genéricos, Logitech Dual Action y F310 en modo D; el mando de Xbox 360 con cable) y el joystick analógico del puerto de juegos (0x201, de 2 o 4 ejes y 4 botones). --lista los enseña con sus ejes, botones y hats; --probar N muestra el estado en vivo; --detectar vuelve a buscar el del puerto de juegos; --calibrar lo calibra (mover a las esquinas y soltar en el centro) y lo guarda en /home/.config/sagui.conf. Los juegos los ven por SDL (SDL_Joystick y SDL_GameController) y DOSBox los usa como el joystick del PC. También en Configuración > Mandos."  },
    { "panel", NULL, false, false, "panel táctil", "panel [mostrar | CLAVE=N... | ps2 | auto | restablecer]", "El panel táctil del portátil (D407): sin argumentos, el modelo reconocido (Synaptics, ALPS, Elantech o ninguno), sus contadores y las opciones. CLAVE=N cambia y guarda en la configuración de la persona: toque, dos_dedos, borde, natural (0/1), sensibilidad (1-10), escribir_ms (0-2000), sin_usb (0/1). ps2 lo usa como ratón PS/2 de siempre (sin gestos); auto vuelve a los gestos. También en Configuración > Teclado. touchpad es el mismo programa."  },
    /* Programación */
    { "cc", "compilar", false, false, "compila C", "cc <programa.c> [-o nombre] [-x87 | -sse2]", "Compila un programa en C y genera un ejecutable (ej.: cc /ejemplos/hola.c -o /tmp/hola; /tmp/hola). Los float/double usan SSE2 si la CPU lo tiene y la FPU x87 si no (Pentium III, Athlon XP); -x87 o -sse2 lo fuerzan. Optimiza por omisión; -O0 lo desactiva (D108)."  },
    { "pascal", NULL, false, false, "compila Pascal", "pascal <programa.pas> [-o nombre] [-x87 | -sse2]", "Compila un programa en Pascal (estilo Turbo Pascal) y genera un ejecutable (ej.: pascal /ejemplos/pascal/hola.pas -o /tmp/hola; /tmp/hola). Unidades crt y sagui (gráficos en una ventana). Optimiza por omisión; -O0 lo desactiva. Más en /ayuda/pascal.md."  },
    { "python", NULL, false, false, "MicroPython", "python [-X heap=16M] [archivo.py | -c código] [argumentos]", "Abre MicroPython (Ctrl+D en una línea vacía sale) o ejecuta un archivo .py. Trae archivos (open), os, json, re, random, time, hashlib, socket, ssl y, en /lib/python, requests, urllib.parse y litemonkey; import busca en la carpeta del script y en /lib/python. python -h da la ayuda; ejemplos en /ejemplos (archivos.py, red.py, json_http.py)."  },
    { "qjs", NULL, false, false, "JavaScript", "qjs [-m] [-e código] [archivo.js] [argumentos]", "Intérprete de JavaScript (QuickJS). Sin argumentos abre un REPL (flechas para el historial, varias líneas, .exit o Ctrl+D salen); con un archivo lo ejecuta (módulo ES si es .mjs o usa import/export) y con -e evalúa código. Trae console, print, setTimeout, scriptArgs y los módulos std (loadFile, writeFile, getenv, exit) y os (sleep, readdir, stat). Un error muestra su traza y devuelve el código 1. Ejemplo: qjs /ejemplos/hola.js."  },
    { "gprolog", "prolog", false, false, "GNU Prolog", "gprolog [--consult-file F] [--query-goal G]", "Abre GNU Prolog (el top-level: | ?-). [fichero]. o consult(fichero) carga un .pl; las consultas terminan en punto; ';' pide otra solución; listing, halt. Trae la biblioteca ISO (listas, findall, format, assert...). Ejemplo: ['/ejemplos/familia.pl']. y abuelo(X, ana)."  },
    { "sagsh", "sh", false, false, "el lenguaje shell", "sagsh [script [args] | -c órdenes]", "Ejecuta un script o abre otro shell. \"ayuda sh\" resume el lenguaje: variables, if, for, while, case, funciones..."  },
    { "litemonkey", NULL, false, false, "base de documentos", "litemonkey [--puerto 7979] [--datos CARPETA] [--sync] [--memoria MB] [--usuario U --clave C] [-v]", "Servidor lite-monkey (D117): base de datos documental al estilo de MongoDB en el puerto 7979; se deja en segundo plano: litemonkey &. Guarda en /home/litemonkey (o /tmp/litemonkey sin /home persistente). Desde Python: import litemonkey; c = litemonkey.Cliente(\"127.0.0.1\"); c.tienda.productos.insert_one({...}). Sin TLS: con --usuario/--clave, solo en la red local. Consola: lmk."  },
    { "lmk", NULL, false, false, "consola de lite-monkey", "lmk [host[:puerto]] [--base NOMBRE] [--usuario U --clave C] [--eval EXPRESIÓN]", "Consola de lite-monkey: show dbs, use BASE, show collections, db.col.find({...}).sort(\"campo\"), it (más resultados), help y exit. Las expresiones son de Python, con true, false y null."  },
    { "chip8asm", NULL, false, false, "ensamblador CHIP-8", "chip8asm fuente.asm [-o rom.ch8] | chip8asm -d rom.ch8 [-o salida.asm]", "Ensambla un programa de CHIP-8/SCHIP/XO-CHIP (mnemónicos de Cowgod, etiquetas, constantes, db/dw, include) o, con -d, lo desensambla. Fuentes de ejemplo en /jogos/chip8/fuentes."  },
    { "chip8-roms", NULL, false, false, "ROM de CHIP-8", "chip8-roms lista [--plataforma chip8|schip|xochip] [--buscar texto] | info clave | bajar clave... | bajar --todas | jugar clave [--url BASE]", "Baja ROM del Chip8 Community Archive (github.com/JohnEarnest/chip8Archive, licencia CC0; no vienen con SaguiOS, se descargan al usarlas) a /home/chip8/roms (o /tmp/chip8/roms si /home no es persistente) con su .json y la atribución. jugar las baja si faltan y abre chip8 con el modo, la velocidad y los quirks del índice (los colores no se pueden). Salen también en el selector de chip8 (marcadas con +). Versión gráfica: chip8-roms-gui. Manual: /ayuda/chip8.md."  },
    /* Programas con ventana */
    { "arquivos", "archivos", false, true, "abre Archivos", "arquivos [carpeta]", "Abre Archivos en una ventana."  },
    { "editor", NULL, false, true, "editor de texto", "editor [archivo]", "Abre el Editor de texto en una ventana."  },
    { "calculadora", NULL, false, true, "calculadora", "calculadora", "Abre la Calculadora en una ventana."  },
    { "markdown", NULL, false, true, "visor de Markdown", "markdown [-t] [archivo.md]", "Abre un documento Markdown formateado y permite editarlo (Ctrl+E alterna). Con -t lo imprime maquetado en el terminal."  },
    { "ayuda-gui", NULL, false, true, "la aplicación Ayuda", "ayuda-gui [TEMA | archivo.md[#apartado]]", "Abre Ayuda (F1 en el escritorio): las guías del kernel y de las aplicaciones, los manuales y las guías de los lenguajes, con índice, enlaces, búsqueda e idiomas. TEMA es el nombre de un documento (lua, guia-kernel) o parte de su título. Sin escritorio imprime el documento en texto. También: ayuda -g TEMA. Ver /ayuda/ayuda.md."  },
    { "mico", NULL, false, true, "editor de código", "mico [carpeta | archivo...] | mico -t archivo", "Abre Mico, el editor de código: explorador, pestañas, resaltado (C, Python, sh, Markdown, CHIP-8), buscar y reemplazar, terminal y problemas; F5 compila y ejecuta. Con -t muestra en el terminal la clase de cada letra. Ayuda: /ayuda/mico.md."  },
    { "tareas", NULL, false, true, "admin. de tareas", "tareas [-t]", "Abre el Administrador de tareas (procesos, rendimiento con CPU, memoria, temperatura y frecuencia, ventanas, red y servicios; también con Ctrl+Mayús+Esc o Ctrl+Alt+Supr). Con -t muestra una instantánea en el terminal."  },
    { "visor", NULL, false, true, "visor de imágenes", "visor [-i] [archivo | carpeta] [x y]...", "Abre imágenes BMP, PPM/PGM/PBM y PNG: ajustar o 1:1, zoom con la rueda o +/-, arrastrar, flechas y AvPág/RePág para la imagen anterior o siguiente, F11 pantalla completa. Con -i muestra formato, tamaño y colores en el terminal."  },
    { "reproductor", NULL, false, true, "reproductor", "reproductor [-t|--volcar] archivo", "Abre un vídeo AVI con MJPEG (426x240 a 30 fps), un MPEG-1 o un MP4 con H.264 (Baseline/Main) y AAC-LC (D276): Espacio pausa, las flechas saltan 5 s, la coma y el punto van cuadro a cuadro, F11 pantalla completa, L bucle, +/- volumen y M silencio. Con -t decodifica sin ventana y da las sumas de cada cuadro (las pruebas); con --volcar los escribe en crudo. El MPEG-1 en MPEG-PS todavía no se decodifica (D129)."  },
    { "paint", NULL, false, true, "dibujo y pintura", "paint [archivo.bmp]", "Abre Paint: lápiz, pincel, goma, líneas, rectángulos, elipses, relleno, cuentagotas y texto; clic izquierdo color principal, derecho secundario. Ctrl+Z deshace, Ctrl+S guarda en BMP, Ctrl+O abre, Ctrl+N nuevo."  },
    { "cipo", "navegador", false, true, "navegador web", "cipo [dirección]", "Abre Cipó, el navegador (HTML como texto, enlaces, formularios GET; HTTP y HTTPS)."  },
    { "chip8-roms-gui", NULL, false, false, "ROM de CHIP-8 (ventana)", "chip8-roms-gui [--url BASE]", "Ventana con la lista del Chip8 Community Archive (CC0): filtro por plataforma, búsqueda, descripción y autores, y botones Descargar, Descargar todas, Jugar y Actualizar índice. También en Inicio > Juegos > ROM de CHIP-8."  },
    /* Juegos */
    { "banana", NULL, false, true, "juego del sagui", "banana", "Abre el juego Sagui Atrapa Bananas."  },
    { "buscaminas", NULL, false, true, "juego de minas", "buscaminas [--nivel 1|2|3|4] [--tam C,F,M] [--semilla N]", "Abre el Buscaminas de SaguiOS: Principiante 9x9/10, Intermedio 16x16/40, Experto 30x16/99 y Personalizado. Clic izquierdo descubre, derecho pone bandera y marca «?», un clic en un número con sus banderas descubre las vecinas. Flechas y espacio, F o M bandera, F2 nueva, 1-4 nivel, R récords; los mejores tiempos van en /home/.config/buscaminas.conf."  },
    { "spider", NULL, false, true, "solitario Spider", "spider [--nivel 1|2|4] [--semilla N] [--autoprueba]", "Abre el Solitario Spider (104 cartas, 10 columnas, 1, 2 o 4 palos). Arrastra las cartas con el ratón; un clic mueve a la mejor columna; F2 partida nueva, Ctrl+Z deshacer, H pista, D reparte. Con --autoprueba comprueba las reglas sin ventana."  },
    { "sagui3d", NULL, false, true, "juego en 3D", "sagui3d [fase]", "Abre el juego Sagui 3D (o solo una fase, indicando el archivo)."  },
    { "chip8", NULL, false, true, "emulador CHIP-8", "chip8 [-m chip8|schip|xochip] [-v instr] [-q quirk=valor] [-p paleta] [-t cuadros] [rom]", "Emulador de CHIP-8, SUPER-CHIP y XO-CHIP. Teclas 1234/QWER/ASDF/ZXCV; P pausa, N paso, F5 reinicia, F10 depurador, F2 paleta, +/- velocidad, F11 pantalla completa, clic derecho: menú. Sin rom, elige entre los juegos de /jogos/chip8. Con -t ejecuta sin ventana y muestra registros y pantalla. Manual: /ayuda/chip8.md."  },
    /* El shell */
    { "clear", "limpiar", true, false, "limpia pantalla", "clear", "Limpia la pantalla."  },
    { "ayuda", NULL, true, false, "esta ayuda", "ayuda [comando]", "Lista los comandos o explica un comando."  },
    { "salir", NULL, true, false, "cierra el shell", "sair [código]", "Cierra el shell (igual que exit)."  },
    { "ola", "hola", false, false, "lista argumentos", "ola [argumentos]", "Imprime los argumentos recibidos (prueba del cargador de programas)."  },
    { "contador", NULL, false, false, "cuenta segundos", "contador [segundos]", "Cuenta segundos (por defecto: 10). Ejecútalo con & para ver la multitarea."  },
    { "falha", "fallo", false, false, "provoca un error", "falha [memoria|kernel|divisao|instrucao]", "Provoca un error a propósito: solo se cierra este programa, el sistema sigue."  },
};
const int qtd_comandos = (int)(sizeof comandos / sizeof comandos[0]);

/* Las secciones de la lista: el primer comando de cada una (la tabla va en ese orden). */
static const struct { const char *primeiro, *titulo; } secoes[] = {
    { "ls", "Archivos y carpetas" },
    { "echo", "Texto" },
    { "ps", "Procesos y sistema" },
    { "reiniciar", "Energía" },
    { "discos", "Discos y USB" },
    { "ifconfig", "Red" },
    { "tar", "Comprimir" },
    { "bip", "Sonido" },
    { "cc", "Programación" },
    { "arquivos", "Programas con ventana" },
    { "banana", "Juegos" },
    { "clear", "El shell" },
};

/* D385: los nombres de antes, en portugués (del SaguiOS original), siguen valiendo para los scripts y la
 * costumbre, pero ya no salen en la ayuda ni en el Tab. «apagar» era rm: sin argumentos, avisa (en español
 * «apagar» es apagar el equipo; ver aviso_nome_antigo). */
static const struct { const char *antigo, *nome; } antigos[] = {
    { "ajuda", "ayuda" }, { "sair", "salir" }, { "onde", "pwd" }, { "apagar", "rm" },
    { "criar-pasta", "mkdir" }, { "remover-pasta", "rmdir" }, { "conta", "wc" }, { "cabeca", "head" },
    { "cauda", "tail" }, { "procurar", "grep" }, { "achar", "find" }, { "espaco", "du" }, { "qual", "which" },
    { "arvore", "tree" }, { "sequencia", "seq" }, { "ligado", "uptime" }, { "livre", "free" },
    { "quem", "whoami" }, { "sim", "yes" }, { "diferenca", "diff" }, { "processos", "ps" },
    { "limpar", "clear" }, { "date", "data" }, { "desligar", "apagar-pc" }, { "frequencia", "frecuencia" },
};
#define QTD_ANTIGOS ((int)(sizeof antigos / sizeof antigos[0]))

static const comando_t *achar_direto(const char *nome)
{
    for (int i = 0; i < qtd_comandos; i++)
        if (compara_texto(comandos[i].nome, nome) == 0 ||
            (comandos[i].apelido && compara_texto(comandos[i].apelido, nome) == 0))
            return &comandos[i];
    return NULL;
}

const comando_t *achar_comando(const char *nome)
{
    const comando_t *c = achar_direto(nome);
    if (c) return c;
    for (int i = 0; i < QTD_ANTIGOS; i++)
        if (compara_texto(antigos[i].antigo, nome) == 0) return achar_direto(antigos[i].nome);
    return NULL;
}

/* «apagar» solo era el alias en portugués de rm: sin argumentos no borra nada y explica qué hacer. */
bool aviso_nome_antigo(char **argv)
{
    if (compara_texto(argv[0], "apagar") != 0 || argv[1]) return false;
    imprimir_em(ERROS, "apagar: para apagar el equipo, «apagar-pc»; para borrar archivos, «borrar archivo» (rm).\n");
    return true;
}

static void sai(const char *s) { escrever_saida(SAIDA, s, (int)tam_texto(s)); }
static void sai_n(const char *s, int n) { if (n > 0) escrever_saida(SAIDA, s, n); }
static void espacos(int n) { static const char e[] = "                                        "; while (n > 0) { int k = n > 40 ? 40 : n; sai_n(e, k); n -= k; } }

static bool com_cor(void) { return sh_cor() && eh_terminal(SAIDA); }

/* Títulos de la ayuda en negrita cian si la salida es un terminal con colores (D263). */
static void titulo(const char *s)
{
    bool cor = com_cor();
    if (cor) sai("\x1b[1;36m");
    sai(s);
    if (cor) sai("\x1b[0m");
}

/* Ancho de la salida: COLUMNS (sagsh la pone al día en cada prompt preguntando al terminal, D385) si la
 * salida es un terminal; 80 en una tubería o un archivo. */
int sh_largura(void)
{
    if (!eh_terminal(SAIDA)) return 80;
    const char *c = var_obter("COLUMNS");
    int n = c ? para_int(c) : 0;
    if (n < 20) n = 80;
    return n > 400 ? 400 : n;
}

/* Escribe el texto partido en líneas de como mucho «ancho» columnas, sin cortar palabras (las de más del
 * ancho se parten). Cada línea nueva lleva «sangria» espacios delante. */
static void sai_ajustado(const char *t, int ancho, int sangria)
{
    int col = 0;
    if (ancho - sangria < 20) sangria = 0;
    while (*t) {
        if (*t == '\n') { sai("\n"); t++; col = 0; continue; }
        if (*t == ' ') { t++; continue; }
        int n = 0;
        while (t[n] && t[n] != ' ' && t[n] != '\n') n++;
        if (col > 0 && col + 1 + n > ancho) { sai("\n"); espacos(sangria); col = sangria; }
        else if (col > 0) { sai(" "); col++; }
        while (n > 0) {
            int k = n;
            if (col + k > ancho) { k = ancho - col; if (k < 1) k = 1; }
            sai_n(t, k);
            t += k; n -= k; col += k;
            if (n > 0) { sai("\n"); espacos(sangria); col = sangria; }
        }
    }
    if (col > 0) sai("\n");
}

static const char *ajuda_sh =
    "El lenguaje de sagsh (como sh/bash):\n"
    "  a; b   a && b   a || b   a | b   a &   ( subshell )   { grupo; }   # comentario\n"
    "  'literal'  \"con $VAR\"  \\x   VAR=valor  $VAR ${VAR:-defecto} ${#VAR} ${VAR%.txt}\n"
    "  $? $$ $! $# $1..$9 $@ $*   $(orden) `orden`   $((1 + 2 * x))   ~   * ? [abc]\n"
    "  > a  >> a  < a  2> e  2>&1  &> a  <<FIN (here-doc)  <<< texto\n"
    "  if orden; then ...; elif ...; else ...; fi     while orden; do ...; done\n"
    "  until orden; do ...; done   for x in a b c; do ...; done   break  continue\n"
    "  case $x in a|b) ...;; *.txt) ...;; *) ...;; esac\n"
    "  nombre() { local v=1; echo $1; return 0; }\n"
    "Scripts: sagsh script.sh args, o un archivo que empiece por #!/bin/sh (ejemplos en /ejemplos).\n"
    "Prompt: variable PS1 con escapes de bash: \\u usuario, \\h máquina, \\w carpeta, \\$ ($ o # si eres root),\n"
    "  \\e[32m colores (\\[ y \\] se aceptan). NO_COLOR desactiva los colores.\n"
    "Al abrirse, el shell lee /etc/sagshrc (de todo el sistema) y después ~/.sagshrc (el tuyo: alias,\n"
    "  variables, PS1, funciones y órdenes de arranque). Un error en ellos avisa y el shell sigue.\n"
    "  sagsh --sin-rc no lee ninguno de los dos.\n"
    "COLUMNS y LINES: el tamaño del terminal (el shell las pone al día en cada prompt).\n"
    "ayuda internos: lista los internos.\n";

/* Atajos del escritorio (D119): los atrapa el gestor de ventanas del kernel. */
static const char *ajuda_atajos =
    "Atajos del escritorio:\n"
    "  Alt+Tab          cambia de ventana (con Alt apretada, cada Tab avanza)\n"
    "  Alt+Mayús+Tab    lo mismo hacia atrás; Esc cancela\n"
    "  Alt+F4           cierra la ventana activa (como la X: pregunta si guarda)\n"
    "  Windows          (sola) abre o cierra el menú Inicio; también Ctrl+Esc\n"
    "  Windows+D        minimiza todo y muestra el escritorio; otra vez, lo restaura\n"
    "  Ctrl+Alt+Supr    Administrador de tareas (también Ctrl+Mayús+Esc)\n"
    "  F11              pantalla completa (si el programa la admite); Esc sale\n"
    "En el Terminal:\n"
    "  Ctrl+Mayús+C / V copiar / pegar      Ctrl+Mayús+T / W  nueva pestaña / cerrarla\n"
    "  Ctrl+Mayús+F     buscar              Ctrl+más / menos  tamaño de la letra\n"
    "  Mayús+RePág/AvPág historial          Ctrl+,            preferencias\n"
    "Más en /ayuda/atajos.md y /ayuda/terminal.md.\n";

static const char *ajuda_internos =
    "Comandos internos de sagsh:\n"
    "  cd pwd echo printf read test [ true false : exit salir return break continue shift\n"
    "  export unset set readonly local env(programa) alias unalias type command\n"
    "  source . eval let exec trap(EXIT) history jobs wait fg bg kill clear ayuda\n"
    "  set -e (sale al primer error)  set -u (variable sin definir es error)  set -x (traza)\n"
    "  set -f (sin comodines)  set -- a b (cambia $1 $2)\n";

/* Una sección de la lista: los comandos [i0, i1) en columnas (de arriba abajo), nombre en negrita. */
static void secao(const char *t, int i0, int i1, int ancho, bool cor)
{
    int w1 = 0, w2 = 0;
    for (int i = i0; i < i1; i++) {
        int a = (int)tam_texto(comandos[i].nome), b = (int)tam_texto(comandos[i].curta);
        if (a > w1) w1 = a;
        if (b > w2) w2 = b;
    }
    int celda = w1 + 2 + w2, sep = 3, n = i1 - i0;
    int ncol = (ancho - 2 + sep) / (celda + sep);
    if (ncol < 1) ncol = 1;
    if (ncol > n) ncol = n;
    int nlin = (n + ncol - 1) / ncol;
    if (cor) sai("\x1b[1;36m");
    sai(t);
    if (cor) sai("\x1b[0m");
    sai("\n");
    for (int l = 0; l < nlin; l++) {
        sai("  ");
        for (int c = 0; c < ncol; c++) {
            int i = i0 + c * nlin + l;
            if (i >= i1) break;
            const comando_t *x = &comandos[i];
            bool ultima = c == ncol - 1 || i + nlin >= i1;
            if (cor) sai("\x1b[1m");
            sai(x->nome);
            if (cor) sai("\x1b[0m");
            espacos(w1 + 2 - (int)tam_texto(x->nome));
            sai(x->curta);
            if (!ultima) espacos(w2 - (int)tam_texto(x->curta) + sep);
        }
        sai("\n");
    }
}

static int secao_de(int i)
{
    for (unsigned s = 0; s < sizeof secoes / sizeof secoes[0]; s++)
        if (compara_texto(comandos[i].nome, secoes[s].primeiro) == 0) return (int)s;
    return -1;
}

/* «ayuda alias»: los nombres en español de cada orden, en columnas. */
static void listar_alias(int ancho, bool cor)
{
    titulo("Otros nombres de las órdenes (alias en español):\n");
    int n = 0, w = 0;
    for (int i = 0; i < qtd_comandos; i++)
        if (comandos[i].apelido) {
            n++;
            int k = (int)(tam_texto(comandos[i].apelido) + tam_texto(comandos[i].nome)) + 4;
            if (k > w) w = k;
        }
    int ncol = (ancho - 2 + 3) / (w + 3);
    if (ncol < 1) ncol = 1;
    int nlin = (n + ncol - 1) / ncol, k = 0;
    const comando_t *v[qtd_comandos];
    for (int i = 0; i < qtd_comandos; i++) if (comandos[i].apelido) v[k++] = &comandos[i];
    for (int l = 0; l < nlin; l++) {
        sai("  ");
        for (int c = 0; c < ncol; c++) {
            int i = c * nlin + l;
            if (i >= n) break;
            if (cor) sai("\x1b[1m");
            sai(v[i]->apelido);
            if (cor) sai("\x1b[0m");
            sai(" = ");
            sai(v[i]->nome);
            if (c < ncol - 1 && i + nlin < n) espacos(w - (int)(tam_texto(v[i]->apelido) + tam_texto(v[i]->nome)));
        }
        sai("\n");
    }
    sai_ajustado("Los nombres en portugués de las versiones anteriores (ajuda, limpar, conta, procurar...) "
                 "también funcionan, para los scripts de antes.", ancho, 0);
}

/* D455: abre la aplicación Ayuda en un tema. Sin escritorio, ayuda-gui imprime el documento con la maquetación de
 * «markdown -t», así que se puede usar igual desde la consola de texto. */
static int abrir_ayuda_gui(const char *tema)
{
    char *av[3] = { "ayuda-gui", (char *)tema, NULL };
    int pid = executar("/bin/ayuda-gui", av);
    if (pid < 0) { imprimir_em(ERROS, "ayuda: no se pudo abrir ayuda-gui (%s)\n", nome_erro(pid)); return 1; }
    return 0;
}

static bool hay_doc_ayuda(const char *tema)
{
    static const char *const dirs[] = { "/ayuda", "/ayuda/lenguajes", "/ayuda/guias" };
    info_arquivo_t inf;
    for (int i = 0; i < 3; i++) {
        char r[160];
        formatar_texto(r, sizeof r, "%s/%s.md", dirs[i], tema);
        if (info_arquivo(r, &inf) >= 0) return true;
    }
    return false;
}

int interno_ajuda(int argc, char **argv)
{
    int ancho = sh_largura();
    bool cor = com_cor();
    if (argc > 1) {
        if (compara_texto(argv[1], "-g") == 0 || compara_texto(argv[1], "--gui") == 0)
            return abrir_ayuda_gui(argc > 2 ? argv[2] : NULL);
        if (compara_texto(argv[1], "sh") == 0 || compara_texto(argv[1], "sagsh") == 0 ||
            compara_texto(argv[1], "shell") == 0) { titulo("El lenguaje de sagsh (como sh/bash):\n"); sai(ajuda_sh + 37); return 0; }
        if (compara_texto(argv[1], "internos") == 0) { sai(ajuda_internos); return 0; }
        if (compara_texto(argv[1], "atajos") == 0 || compara_texto(argv[1], "teclas") == 0) { sai(ajuda_atajos); return 0; }
        if (compara_texto(argv[1], "alias") == 0) { listar_alias(ancho, cor); return 0; }
        const comando_t *c = achar_comando(argv[1]);
        if (!c) {
            if (!interno_achar(argv[1]) && hay_doc_ayuda(argv[1])) return abrir_ayuda_gui(argv[1]);   /* D455 */
            if (interno_achar(argv[1])) { imprimir("%s: comando interno del shell (ayuda internos)\n", argv[1]); return 0; }
            imprimir("ayuda: no conozco la orden %s (escribe «ayuda» para ver la lista)\n", argv[1]);
            return 1;
        }
        titulo("Uso:");
        imprimir(" %s\n", c->uso);
        sai_ajustado(c->explicacao, ancho, 0);
        texto_t t = {0};
        if (c->apelido) tx_junta(&t, c->apelido);
        for (int i = 0; i < QTD_ANTIGOS; i++)
            if (compara_texto(antigos[i].nome, c->nome) == 0) {
                if (t.n) tx_junta(&t, ", ");
                tx_junta(&t, antigos[i].antigo);
                tx_junta(&t, " (el de antes)");
            }
        if (t.n) { titulo("Otros nombres:"); imprimir(" %s\n", t.s); }
        tx_liberar(&t);
        imprimir("Tipo: %s\n", c->interno ? "comando interno del shell" : "programa en /bin");
        return 0;
    }
    titulo("Órdenes de SaguiOS");
    sai(" - «ayuda ORDEN» explica una.\n");
    int i0 = 0, s0 = secao_de(0);
    for (int i = 1; i <= qtd_comandos; i++) {
        int s = i < qtd_comandos ? secao_de(i) : -2;
        if (s == -1) continue;
        sai("\n");
        secao(s0 >= 0 ? secoes[s0].titulo : "Otras", i0, i, ancho, cor);
        s0 = s; i0 = i;
    }
    sai("\n");
    sai_ajustado("Redirigir: orden > archivo, >> archivo, < archivo, 2>&1.  Tubería: orden1 | orden2.  "
                 "Segundo plano: orden &.  Tab completa nombres; flechas: historial; Ctrl+R busca en él.", ancho, 0);
    sai_ajustado("Más ayuda: «ayuda sh» (el lenguaje del shell), «ayuda internos», «ayuda alias» (nombres en "
                 "español), «ayuda atajos» (teclas). Tu configuración: ~/.sagshrc. «ayuda -g TEMA» abre la aplicación "
                 "Ayuda (F1 en el escritorio) con las guías y los manuales.", ancho, 0);
    return 0;
}
