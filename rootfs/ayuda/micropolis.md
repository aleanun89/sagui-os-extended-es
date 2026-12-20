# Micropolis

**Micropolis** (Inicio > Juegos > Estrategia y simulación > Micropolis) es el simulador de ciudades de Will Wright, el código libre que Electronic Arts
liberó con la GPL v3. Aquí va con el motor en C puro de MicropolisCore y un cliente nuevo hecho para SaguiOS con la SDL 2.
Se abre en una ventana de 1180x740, que puedes estirar; no baja de 900 píxeles de ancho. La interfaz está pensada para
1024x768 y 1366x768. Las partidas se guardan en `/home/micropolis/`.

## Cómo se juega

1. A la izquierda eliges la herramienta (iconos agrupados: herramientas, zonas, transporte, energía, servicios y parques).
   Al pasar el ratón por encima, un globo dice qué hace, cuánto cuesta y su tecla; sobre el mapa, la silueta de lo que vas a
   construir lleva el coste debajo (en rojo si no llega el dinero).
2. Haz clic en el mapa para construir; arrastra para trazar carreteras, vías y cables. El clic derecho (sin mover) es el bulldozer.
3. Construye una central eléctrica, tiéndela con cables hasta las zonas y pon carreteras: las zonas residenciales,
   comerciales e industriales crecen según la demanda (las barras R, C e I del panel derecho).
4. Vigila los avisos: aparecen arriba, sobre el mapa, y se cierran solos (la línea de abajo dice cuánto les queda; con el ratón
   encima se quedan). Un clic en uno lleva la cámara a la zona del suceso.

## Controles

- Rueda del ratón sobre el mapa (sin ventanas abiertas): zoom de cinco niveles (16, 24, 32, 48 y 64 píxeles por casilla).
  También `+` y `-`, o los botones de lupa de la esquina del mapa.
- Mover el mapa: flechas, arrastrar con el botón central o el derecho, dejar el ratón en el borde del mapa o hacer clic en el
  minimapa (también arrastrando).
- Espacio: pausa. `1` a `4`: pausa, lenta, normal y rápida (también los botones de arriba a la derecha).
- `Q` consultar, `B` bulldozer, `R` `C` `I` zonas, `T` carretera, `V` vía, `E` cable, `U` central de carbón, `X` central
  nuclear, `P` comisaría, `F` bomberos, `H` hospital, `G` iglesia, `S` estadio, `O` puerto, `A` aeropuerto, `K` parque, `Y` árboles.
- `F2` presupuesto, `F3` evaluación, `F4` cambia la capa del minimapa, `F1` ayuda, `F5` superficie o subsuelo, `F6` arte nuevo o clásico,
  `F7` pliega o despliega el panel derecho. `F11` o `Alt+Intro` pantalla completa (también el botón de las cuatro esquinas, abajo a la izquierda del mapa, el interruptor
  de Ajustes o `micropolis --pantalla-completa`; se recuerda para la próxima vez). En pantallas grandes la interfaz se amplía sola
  (Ajustes > Tamaño de la interfaz: Auto, 100, 125, 150 o 200 %) y el espacio que sobra en las panorámicas va al mapa.
  `Ctrl+N` ciudad nueva, `Ctrl+O` abrir, `Ctrl+S` guardar. `Esc` cierra la ventana abierta; si no hay ninguna, sale del juego.

## Aspecto

El mapa es el arte original de Electronic Arts remasterizado (escalado con xBR y con colores más suaves) con el terreno, el agua,
los bosques, las carreteras, las vías y los cables dibujados de nuevo: costas y orillas suaves, tráfico con coches y pasos de
cebra. La interfaz es oscura y toma el color de acento del tema de SaguiOS (Configuración > Apariencia).

## Ventanas

- **Presupuesto:** tasa de impuestos (botones o deslizador), financiación de policía, bomberos y carreteras con deslizadores (si
  se apaga el reparto automático), ingresos, gastos, balance y fondos. Se cobra y se paga una vez al año.
- **Evaluación:** opinión pública, problemas principales, categoría, puntuación y el historial de población, economía, crimen y
  contaminación en gráficas de área (10 o 120 años).
- **Minimapa** (panel derecho) con capas, que se cambian con sus flechas o con `F4`, y una leyenda de color: ciudad, residencial, comercial, industrial, energía, tráfico, contaminación, crimen, valor del suelo y población.
- **Escenarios:** ocho ciudades con desastre y objetivo (Dullsville, San Francisco, Hamburgo, Berna, Tokio, Detroit, Boston y Río).

## Ciudad nueva: tamaño y terreno

El diálogo de ciudad nueva (`Ctrl+N` o el botón Nueva) elige el **tamaño del mapa**: pequeño (96x80), clásico (120x100, el de
siempre), grande (160x128), muy grande (200x168) o enorme (256x208); y el **terreno**: aleatorio (como el original), vacío
(solo tierra llana, para construir desde cero), con río, con lagos, con bosques o isla. Los árboles y lagos se reparten según
la superficie del mapa. Una ciudad que no es de 120x100 lleva al principio del fichero una cabecera con su tamaño, así que el
Micropolis clásico no la abre; las de 120x100 se guardan igual que siempre. También `micropolis --mundo 0-4 --terreno 0-5`.

## Módulos de ampliación

Al crear una ciudad (`Ctrl+N` o el botón Nueva) se pueden activar nueve módulos, que se guardan con la ciudad; sin ninguno, el
juego es el original. Las ciudades con módulos llevan un bloque añadido al final del fichero que el juego clásico no lee.

- **Carreteras:** avenida (más capacidad) y autovía (mucha capacidad, pero no da acceso a las zonas y contamina más). Se
  trazan sobre carretera o la crean.
- **Control de tráfico:** semáforos y rotondas en los cruces; un cruce sin control atasca, uno con rotonda casi nada.
- **Agua (subsuelo):** tuberías, bomba (junto al agua da más y necesita electricidad), depósito y depuradora. Las zonas sin
  agua crecen menos, como sin electricidad; el agua sin depurar contamina un poco.
- **Transporte público:** paradas de autobús sobre la carretera, vía y paradas de tranvía, y túneles y estaciones de metro en
  el subsuelo. Dos paradas unidas forman una línea: quita coches de las calles y sube el valor del suelo alrededor.
- **Impuestos por sector:** un impuesto para las viviendas, otro para el comercio y otro para la industria, cada uno con su
  deslizador en el Presupuesto. Cada impuesto frena o anima la demanda de su sector (las barras R, C e I) y recauda sobre su
  parte de la población; el impuesto medio de la ciudad, el que miran la evaluación y los avisos, es la media de los tres.
- **Turismo:** la ciudad atrae visitantes según su atractivo: parques y fuentes, costa urbanizada, bosques, estadios, puertos,
  aeropuertos y valor del suelo suman; el crimen y la contaminación restan. Vienen de la propia ciudad y de las ciudades
  vecinas conectadas por carretera, tren o metro (el aeropuerto trae más). Duermen en **hoteles** (herramienta Hotel, grupo
  Turismo): una zona comercial de 3x3 que necesita corriente y calle y que crece si vienen más visitantes de los que caben
  y se vacía si sobran plazas. La **tasa hotelera** (Presupuesto o ventana Turismo) se cobra con los impuestos; cada punto
  espanta un 3 % de los visitantes. Los hoteles con clientes suben el valor del suelo de alrededor y el comercio cercano
  crece con el gasto de los visitantes. La ventana **Turismo** (botón del hotel arriba) explica el atractivo y lista los
  hoteles; la capa «Hoteles» del minimapa los pinta de rojo (vacíos) a verde (llenos).
- **Energía solar:** la **central solar** (grupo de electricidad, 3x3, 1300 $) no contamina ni explota, pero da mucha
  menos energía que una de carbón (unas 180 casillas de media frente a 700), más en verano que en invierno, y cuesta 25 $ al
  año de mantenimiento. Si se quema o se derriba una parte, se pierde entera. La capa «Solar» del minimapa muestra la red eléctrica y las centrales solares, con su leyenda.
- **Educación:** grupo Educación de la barra de herramientas. Cada edificio necesita **calle al lado** (cualquier vía; los
  pasos a nivel también valen) y **corriente** a dos casillas como mucho; si no, no funciona y sale en gris con un punto rojo.

  | Edificio | Tamaño | Coste | Mantenimiento al año | Alcance |
  |---|---|---|---|---|
  | Colegio | 3x2 | 700 $ | 50 $ | 12 casillas |
  | Instituto | 3x2 | 1200 $ | 80 $ | 16 casillas |
  | Universidad | 4x3 | 4000 $ | 200 $ | 24 casillas |
  | Biblioteca | 2x2 | 500 $ | 30 $ | 12 casillas |
  | Pistas deportivas | 2x2 | 300 $ | 20 $ | 8 casillas |

  Las viviendas a su alcance son más atractivas (crecen más) y su suelo vale más. Con los vecinos cubiertos se calcula la
  **educación media** de la ciudad (de 0 a 100; cada edificio atiende a un número limitado de vecinos, así que una ciudad
  grande necesita varios). Con educación media por encima de 40 la ciudad atrae **industria limpia**: sube la demanda
  industrial y baja la contaminación junto a las industrias. Las pistas además suben el **turismo**. Los avisos dicen si
  falta un colegio en un barrio, si hay pocos institutos, bibliotecas o ninguna universidad, y si un edificio se queda sin
  calle o sin corriente. La capa «Educación» del minimapa pinta los barrios de rojo (sin escuelas), pasando por amarillo, a azul (todos los niveles).
- **Aparcamientos:** el **aparcamiento** (grupo Carreteras y cruces, 3x2, 250 $, 15 $ al año) necesita calle al lado pero no
  corriente. Los viajes que salen de comercios o industrias a menos de 8 casillas de uno dejan la mitad de tráfico; el aviso
  señala los atascos junto a comercios o industrias que no tienen aparcamiento. Capa «Aparcamientos» del minimapa.

Los hoteles (pequeño, mediano y torre según su nivel), la central solar y los edificios nuevos se
dibujan con el pixel art del mantenedor (CC BY 4.0). `micropolis --modulos todos --demo-educacion` pone de ejemplo una
universidad, colegios, institutos, una biblioteca, pistas y aparcamientos.

Los edificios del subsuelo (**bomba, depósito, depuradora y estación de metro**) ocupan también su casilla en la superficie:
no se puede construir encima, necesitan **calle al lado** (si no, no funcionan y salen con un punto rojo) y, si se queman o se
derriban, se pierden; las tuberías y los túneles siguen debajo. Una bomba sin corriente no bombea. Los viajes solo van en
autobús, tranvía o metro si la línea lleva cerca del destino; si no, van en coche. Los avisos explican lo que falla (estación
sin conectar, red sin bomba, zonas sin agua) y la tarjeta de módulos del Resumen da un consejo: al pulsarlo, la vista va al sitio.

Con el arte nuevo, la policía, los bomberos y los hospitales se ven con dibujos nuevos; `F6` (o `micropolis --clasico`)
vuelve a los de siempre. `micropolis --mapa-moderno` prueba un mapa entero redibujado (prototipo).

`F5` (o el botón sobre las lupas) cambia entre la superficie y el **subsuelo**, donde se ven las tuberías y el metro con la
ciudad en transparencia; el clic derecho allí excava. Cada módulo añade su capa al minimapa: Vías, Agua, Transporte, Hoteles, Solar, Educación y Aparcamientos. Cada módulo tiene un
mantenimiento anual que sale en el presupuesto. `micropolis --modulos todos --demo-modulos` abre una ciudad con un ejemplo de
cada cosa.

## Música

El juego toca de fondo seis piezas para piano de dominio público (Satie y Joplin) en orden aleatorio. En **Ajustes** se apaga
la música y se cambia su volumen (de 0 a 10); se guarda con los demás ajustes. `micropolis --sin-musica` arranca sin ella.
Los créditos están en `/apps/micropolis/musica/CREDITOS.txt`.

## Idioma

Micropolis está en **español, inglés, portugués, francés e italiano**. De serie sale en el idioma del sistema (el de
Configuración); en **Ajustes > Idioma** se elige otro, que se guarda con los demás ajustes («Del sistema» vuelve al de serie).
`micropolis --idioma en` (o `es`, `pt`, `fr`, `it`) lo fuerza al arrancar.

## Licencia

GPL v3 con los términos adicionales de Electronic Arts (sin derechos sobre la marca SimCity). Origen y cambios:
`/apps/micropolis/ORIGEM.md`. No entra en la variante sin GPL.
