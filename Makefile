# JetSim - plain Makefile (Ubuntu / AROS). Code::Blocks users: open jetsim.cbp
CC      ?= gcc
CFLAGS  = -std=c89 -pedantic -Wall -Wno-long-long $(shell sdl2-config --cflags)
# make DEBUG=1  ->  -g -O0 -D_DEBUG (GL error checks + console logging)
ifdef DEBUG
CFLAGS += -g -O0 -D_DEBUG
else
CFLAGS += -O2
endif
LIBS    = $(shell sdl2-config --libs) -lGL -lm
SRC     = src/main.c src/plat.c src/vmath.c src/mesh.c src/font.c src/models.c src/terrain.c \
          src/assets.c src/objload.c src/atmos.c src/world.c src/darray.c src/objects.c src/particles.c src/weapons.c src/effects.c src/flight.c src/aircraft_defs.c src/camera.c
OBJ     = $(SRC:.c=.o)

jetsim: $(OBJ)
	$(CC) -o $@ $(OBJ) $(LIBS)

$(OBJ): $(wildcard src/*.h)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJ) jetsim

.PHONY: clean
