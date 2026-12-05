# synthrom200 synthetic ROM - Makefile.
#
#   make        build mksynthrom and generate ../roms/synthrom200 (512 KB)
#   make clean

CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -Wall -Wextra

.PHONY: all clean

all: mksynthrom ../roms/synthrom200

mksynthrom: mksynthrom.c
	$(CC) $(CFLAGS) -o $@ $<

../roms/synthrom200: mksynthrom
	mkdir -p ../roms
	./mksynthrom ../roms/synthrom200

clean:
	rm -f mksynthrom
