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

.PHONY: all clean verify test

all: mksynthrom ../roms/synthrom200

verify: ../roms/synthrom200
	sh verify.sh

# Unit tests for the encoder and the symbolic two-pass assembler (asm.h).
test: asm_test
	./asm_test


mksynthrom: mksynthrom.c asm.h latin1.h oscalls.h commands.h irq.h \
		oscommands.h start.h reset.h modules.h calls.h vdu.h bytes.h sprites.h gstrans.h clock.h input.h c/image.inc
	$(CC) $(ROM_CFLAGS) -o $@ $<


asm_test: asm_test.c asm.h oscalls.h commands.h irq.h \
		oscommands.h start.h reset.h modules.h calls.h vdu.h bytes.h sprites.h gstrans.h clock.h input.h c/image.inc mksynthrom.c
	$(CC) $(ROM_CFLAGS) -o $@ asm_test.c


../roms/synthrom200: mksynthrom
	mkdir -p ../roms
	./mksynthrom ../roms/synthrom200

clean:
	rm -f mksynthrom asm_test ../roms/synthrom200
