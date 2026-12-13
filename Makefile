# Produces bosconian.exe with MSYS2's MinGW-w64. Not built by the author - first compile is yours.
#
# From WSL2 (default; calls the Windows gcc.exe through interop, keep the project under /mnt/c/...):
#     make
# From an MSYS2 MINGW64 shell (OS=Windows_NT there):
#     make
# Different MSYS2 location:  make MINGW=/mnt/d/msys64/mingw64 WINROOT=D:/msys64/mingw64
MINGW   ?= /mnt/c/msys64/mingw64
WINROOT ?= C:/msys64/mingw64
ifeq ($(OS),Windows_NT)
CC      = gcc
WINDRES = windres
SDLINC  = $(shell sdl2-config --cflags)
DLLDIR  = $(shell dirname $$(which gcc))
else
CC      = $(MINGW)/bin/gcc.exe
WINDRES = $(MINGW)/bin/windres.exe
SDLINC  = -I$(WINROOT)/include/SDL2
DLLDIR  = $(MINGW)/bin
endif
CFLAGS  += -O2 -Wall -Isrc $(SDLINC)
LDLIBS  += -lmingw32 -lSDL2main -lSDL2 -mwindows -static-libgcc
SRC = src/dim.c src/title.c src/score.c src/world.c src/game.c src/player.c src/base.c src/enemy.c src/perf.c src/settings.c src/opm.c src/music.c src/audio.c src/soundtest.c src/sdl/title_sw.c src/sdl/main.c

.DEFAULT_GOAL := bosconian.exe

res/bosconian_res.o: res/bosconian.rc res/bosconian.ico
	$(WINDRES) -O coff -i res/bosconian.rc -o $@

bosconian.exe: res/bosconian_res.o $(SRC) src/dim.h src/title.h src/score.h src/world.h src/game.h src/player.h src/base.h src/enemy.h src/perf.h src/settings.h src/opm.h src/music.h src/audio.h src/soundtest.h src/sdl/title_sw.h
	$(CC) $(CFLAGS) -o $@ $(SRC) res/bosconian_res.o $(LDLIBS)
	cp -f $(DLLDIR)/SDL2.dll .
coverage:
	python3 tools/port_coverage.py
.PHONY: coverage clean
clean:
	rm -f bosconian.exe SDL2.dll res/bosconian_res.o
