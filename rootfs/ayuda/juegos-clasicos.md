<!-- categoria: Juegos y aplicaciones; orden: 51; titulo: Juegos clásicos -->
# Juegos clásicos: Banana, Spider, Buscaminas y Sagui 3D

Cuatro juegos que vienen con el sistema y no necesitan datos extra. Están en **Inicio > Juegos**: **Sagui Atrapa Bananas**
y **Sagui 3D** en Acción, **Solitario Spider** y **Buscaminas** en Clásicos y puzles. Los dibujos y los sonidos son propios de SaguiOS.

## Sagui Atrapa Bananas

Un sagui abajo, bananas que caen desde arriba.

- **Flechas** izquierda y derecha: mover al sagui.
- Cada banana atrapada vale un punto. Una banana que llega al suelo quita una vida: tienes **3**.
- La velocidad sube con los puntos.
- El juego guarda el récord de la sesión. Si hay un pendrive montado en `/usb`, el récord también se guarda allí.

## Solitario Spider

El solitario con dos barajas de 104 cartas y 10 columnas.

- Mueve una carta, o una escalera descendente del mismo palo, arrastrándola con el ratón. Un clic la lleva a la mejor
  columna.
- Sobre una carta solo puedes poner una de valor una unidad mayor (de cualquier palo), o una columna vacía.
- Cuando juntas K a A del mismo palo, la escalera se retira sola.
- **Niveles**: 1, 2 o 4 palos. Con 4 palos es el más difícil.
- Teclas: **F2** partida nueva, **Ctrl+Z** deshacer, **H** o **P** pista, **D** o **Espacio** reparte las cartas que quedan,
  **Esc** cancela un arrastre.

## Buscaminas

El clásico: descubre todas las casillas sin minas.

- **Niveles**: Principiante (9x9 con 10 minas), Intermedio (16x16 con 40), Experto (30x16 con 99) y Personalizado. Las teclas
  **1**, **2** y **3** eligen nivel y **4** el personalizado.
- Clic izquierdo descubre. Clic derecho pone una bandera (y, si la marca está activada, un «?»).
- Un clic sobre un número que ya tiene todas sus banderas descubre las casillas vecinas.
- Con el teclado: flechas para moverte, **Espacio** o **Intro** descubre, **F** o **M** pone bandera, **F2** partida nueva,
  **R** muestra los récords y **Q** activa o quita la marca «?».
- La primera casilla que abres nunca es una mina.

## Sagui 3D

Un juego en primera persona por un laberinto de piedra. El sagui tiene que juntar bananas para abrir la cerca de la salida
en cada una de las tres fases, mientras los monos-prego intentan robarle las bananas.

- **Flechas**: andar y girar. **Shift** corre.
- **Ctrl**, **Espacio** o un clic: lanzar semillas de jabuticaba con la honda. Tres semillas aturden a un mono, que huye.
- **B**: dejar una cáscara de banana en el suelo, para que un mono resbale.
- El ratón gira la vista.
- **Esc**: pausa. En pausa, **Q** sale del juego.
- Al terminar una fase, **Intro** pasa a la siguiente. Al final, **Intro** vuelve a jugar y **Esc** sale.

Las fases están en `/jogos/sagui3d` y vienen con el sistema. Puedes abrir una sola fase con `sagui3d archivo.txt`.

## Límites

- Sagui 3D funciona en equipos lentos, pero se salta cuadros para mantener la velocidad del juego.

## Otras guías

- [Juegos portados](juegos-portados.md)
- [Emuladores](emuladores.md)
- [Atajos de teclado](atajos.md)
