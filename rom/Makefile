# SPDX-License-Identifier: Apache-2.0
# Provenance: synthrom200 original clean-room ROM generator; see NOTICE.
# synthrom200 synthetic ROM - Makefile.
#
#   make        build mksynthrom and generate ../roms/synthrom200 (512 KB)
#   make clean

CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -Wall -Wextra
# The ported generator records many branch-label indices it never reuses;
# keep the build warning-clean without editing ported code.
ROM_CFLAGS = $(CFLAGS) -Wno-unused-variable

.PHONY: all clean verify

all: mksynthrom ../roms/synthrom200

verify: ../roms/synthrom200
	sh verify.sh


mksynthrom: mksynthrom.c
	$(CC) $(ROM_CFLAGS) -o $@ $<


../roms/synthrom200: mksynthrom
	mkdir -p ../roms
	./mksynthrom ../roms/synthrom200

clean:
	rm -f mksynthrom ../roms/synthrom200
