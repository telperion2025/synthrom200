# SPDX-License-Identifier: Apache-2.0
# Provenance: synthrom200 original (vendored from SOPHIE, telperion2025/SOPHIE); see NOTICE.
# SOPHIE - top-level Makefile.
# Host build (spec section 10): plain make, C11, no heavier build system.
#
#   make          build the emulator library, tests and benchmark
#   make test     build and run the full test suite
#   make bench    run the C benchmark (and the JS reference bench if node exists)
#   make clean

CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -Wall -Wextra
SUBDIRS  = emu

.PHONY: all test bench rom rom-test acceptance verify-rom check rcf oracle host-x11 clean $(SUBDIRS)

all: $(SUBDIRS)

$(SUBDIRS):
	$(MAKE) -C $@ CC="$(CC)" CFLAGS="$(CFLAGS)"

rom:
	$(MAKE) -C rom CC="$(CC)" CFLAGS="$(CFLAGS)"

rom-test:
	$(MAKE) -C rom CC="$(CC)" CFLAGS="$(CFLAGS)" test

acceptance: rom
	sh rom/acceptance.sh

verify-rom: rom
	sh rom/verify.sh

check:
	$(MAKE) all
	$(MAKE) test
	$(MAKE) rom-test
	$(MAKE) acceptance
	$(MAKE) verify-rom

# RCF acceptance driver (R200-I07): deterministic checks + Arculator probe.
rcf:
	sh scripts/rcf-acceptance.sh

# Behavioural comparison against a local real-ROM oracle (R200-I05).
# Needs a ROM at specroms-devuseonly/ROM200 (or ORACLE=path); not part of check.
oracle:
	sh scripts/oracle-check.sh

test:
	$(MAKE) -C emu CC="$(CC)" CFLAGS="$(CFLAGS)" test

bench:
	$(MAKE) -C emu CC="$(CC)" CFLAGS="$(CFLAGS)" bench

host-x11:
	$(MAKE) -C emu CC="$(CC)" CFLAGS="$(CFLAGS)" host-x11

clean:
	$(MAKE) -C emu clean
	$(MAKE) -C rom clean
