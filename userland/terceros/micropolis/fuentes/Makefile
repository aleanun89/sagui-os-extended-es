# Micropolis C -- build del motor en C puro y del cliente SDL2.
#
# Uso (con Docker):
#     docker build -t micropolis-c .
#     docker run --rm -v "$(pwd)":/src micropolis-c make
#
# Uso (nativo, si tienes gcc y SDL2):
#     make

CC      ?= gcc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter
# -MMD -MP genera los ficheros .d con las dependencias de cabeceras: sin esto,
# un cambio en mp_sim.h NO recompila los .c que lo incluyen y al enlazar se
# mezclan structs con distinto layout -> fallos de segmentacion.
CFLAGS  += -MMD -MP
CPPFLAGS += -Iinclude
LDFLAGS ?=

SDL_PKGS := sdl2 SDL2_image SDL2_ttf
SDL_CFLAGS := $(shell pkg-config --cflags $(SDL_PKGS) 2>/dev/null)
SDL_LIBS   := $(shell pkg-config --libs   $(SDL_PKGS) 2>/dev/null)
ifneq ($(strip $(SDL_LIBS)),)
    CPPFLAGS += $(SDL_CFLAGS)
    LDLIBS   += $(SDL_LIBS)
else
    LDLIBS += -lSDL2 -lSDL2_image -lSDL2_ttf
endif

# `floor()` y el resto de la familia matematica viven en libm (glibc). El
# cliente los usa para convertir pixeles en coordenadas de tile.
LDLIBS += -lm

# Fuentes del motor en C (independiente del cliente).
CORE_SRC := $(wildcard src/core/*.c) $(wildcard src/ext/*.c)
CORE_OBJ := $(CORE_SRC:.c=.o)

# Fuentes del cliente SDL2.
UI_SRC   := $(wildcard src/ui/*.c)
UI_OBJ   := $(UI_SRC:.c=.o)

BIN      := build/micropolis-c
LIB      := build/libmicropolis.a

.PHONY: all core ui clean test tileset docker-build docker-test

all: $(BIN)

core: $(LIB)

ui: $(BIN)

$(LIB): $(CORE_OBJ)
	@mkdir -p $(dir $@)
	ar rcs $@ $^

$(BIN): $(UI_OBJ) $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(UI_OBJ) $(LIB) $(LDLIBS)

%.o: %.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -c $< -o $@

# Dependencias generadas por -MMD.
DEPS := $(CORE_SRC:.c=.d) $(UI_SRC:.c=.d) tests/diff_test.d
-include $(DEPS)

# --- Pruebas ------------------------------------------------------------

# Comprobacion de que el atlas de tiles coincide con los tiles sueltos.
tileset:
	python3 tools/verify_tileset.py $(TILES_DIR)

# Paridad del port contra la referencia en C++ (requiere el core original).
test: $(BIN) build/mp_diff_test
	./build/mp_diff_test

build/mp_diff_test: tests/diff_test.c $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $< $(LIB)

# Paridad completa: el motor en C y la referencia C++ deben imprimir
# exactamente las mismas huellas de estado.
SEED ?= 12345

parity: build/mp_diff_test
	$(MAKE) -f Makefile.ref ref
	@echo "--- Referencia C++ (32 bits) ---"
	./build/mp_ref $(SEED) | tee build/ref.txt
	@echo "--- Port en C ---"
	./build/mp_diff_test $(SEED) | tee build/c.txt
	@echo "--- Comparacion ---"
	@diff -u build/ref.txt build/c.txt && echo "PARIDAD OK: los motores coinciden bit a bit"

# Pruebas unitarias de la capa base.
unit: build/mp_test_powergrid
	./build/mp_test_powergrid

build/mp_test_powergrid: tests/test_powergrid.c $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $< $(LIB)

# Sonda de diagnostico: vuelca el mapa de un escenario tile a tile.
build/mp_scen_probe_c: tests/scen_probe.c $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $< $(LIB)

# Sonda de diagnostico: estado del PRNG tras cada columna de mapScan.
build/mp_scen_cols_c: tests/scen_cols.c $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $< $(LIB)

# Todas las comprobaciones.
check: unit parity

# --- Docker -------------------------------------------------------------

TILES_DIR ?= ../laszlo/micropolis/resources/images/tiles

docker-build:
	docker build -t micropolis-c .

docker-test: docker-build
	docker run --rm -v "$(PWD)":/src -w /src micropolis-c make test

clean:
	rm -rf build
	rm -f $(CORE_OBJ) $(UI_OBJ) $(CORE_SRC:.c=.d) $(UI_SRC:.c=.d) tests/diff_test.d
