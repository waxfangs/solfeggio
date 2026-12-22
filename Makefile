.RECIPEPREFIX = >
CC     ?= gcc
CFLAGS ?= -O2
CFLAGS += -Wall -Wextra -std=gnu99
# the Brick's chip
ifeq ($(shell uname -m),aarch64)
CFLAGS += -mcpu=cortex-a53
endif

SRC = main.c audio.c light.c battery.c log.c ui.c draw.c sound.c
HDR = $(wildcard *.h)

solfeggio: $(SRC) $(HDR)
> $(CC) $(CFLAGS) -O3 $(shell sdl2-config --cflags) -o $@ $(SRC) $(shell sdl2-config --libs) -lm -lpthread

# the Brick Pro's own system: copy the Apps folder onto the SD card
trimui: solfeggio
> rm -rf dist && mkdir -p dist/Apps/SOLFEGGIO/licenses
> cp solfeggio README.txt trimui/launch.sh trimui/config.json trimui/icon.png trimui/controls.cfg dist/Apps/SOLFEGGIO/
> cp licenses/*.txt dist/Apps/SOLFEGGIO/licenses/
> chmod +x dist/Apps/SOLFEGGIO/solfeggio dist/Apps/SOLFEGGIO/launch.sh

# PC-only: the sound by itself: pitch, left/right, clipping, clicks, memory, and hours of playing
HOURS ?= 8
sound: test/sound_test.c sound.c sound.h
> $(CC) $(CFLAGS) -O3 -o sound_test test/sound_test.c sound.c -lm -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free
> ./sound_test $(HOURS)

# PC-only: the real app, buttons and all, on a pretend Brick (no SDL needed); pictures go in shots
FAKE = -Itest/sdl -Itest -DPROC_ASOUND='"/tmp/solfeggio-brick/asound"' -DBACKLIGHTS='"/tmp/solfeggio-brick/light/*/brightness"' -Dmain=solfeggio_main
brick: test/brick.c test/sdl/SDL.h $(SRC) $(HDR)
> $(CC) $(CFLAGS) -O3 $(FAKE) -o brick test/brick.c $(SRC) -lm -lpthread
> ./brick 1 shots
> ./brick 2 shots
> ./brick 4 shots

# PC-only: ten pretend minutes of random presses, with the memory and undefined-behaviour checkers
mash: test/brick.c test/sdl/SDL.h $(SRC) $(HDR)
> $(CC) $(CFLAGS) -g $(FAKE) -fsanitize=address,undefined -fno-sanitize-recover=undefined -o brick-mash test/brick.c $(SRC) -lm -lpthread
> ./brick-mash 3 shots

clean:
> rm -rf solfeggio dist sound_test brick brick-mash shots

.PHONY: trimui clean sound brick mash
