# SPDX-License-Identifier: Apache-2.0
# Provenance: synthrom200 original; see NOTICE.
# synthrom200 - top-level Makefile.
#
#   make            build rom/mksynthrom and generate roms/synthrom200
#   make rom-test   unit tests for the encoders and the assembler layer
#   make verify-rom check roms/synthrom200 against rom/synthrom200.sha256
#   make arculator  boot and keyboard test on Arculator (1, 2 and 4 MB A3000)
#   make programs   run programs from a floppy on Arculator (after make arculator)
#   make check      rom-test + verify-rom + arculator + programs
#   make camp       full boot camp in Arculator (~30 min); report in camp-out/report.md
#   make clean

CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -Wall -Wextra

.PHONY: all rom rom-test verify-rom arculator programs camp check clean

all: rom

rom:
	$(MAKE) -C rom CC="$(CC)" CFLAGS="$(CFLAGS)"

rom-test:
	$(MAKE) -C rom CC="$(CC)" CFLAGS="$(CFLAGS)" test

verify-rom: rom
	sh rom/verify.sh

arculator: rom
	sh scripts/arculator-test.sh

programs: rom
	python3 scripts/camp/programs.py

camp: rom
	sh scripts/camp/run.sh

check:
	$(MAKE) rom-test
	$(MAKE) verify-rom
	$(MAKE) arculator
	$(MAKE) programs

clean:
	$(MAKE) -C rom clean
