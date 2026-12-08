# SPDX-License-Identifier: Apache-2.0
# Provenance: synthrom200 original RCF acceptance driver; see NOTICE.
#!/bin/sh
# RCF (ROM200 Core Final) acceptance driver (R200-I07).
#
# One command that runs every deterministic check this repo can make on its
# own, and reports whether a visual Arculator boot could be attempted.  It
# is deliberately honest: the non-visual checks are authoritative, and a
# visual RCF capture (R200-I04) is *not* performed or claimed here when
# Arculator is unavailable.
#
# Usage: scripts/rcf-acceptance.sh   (or: make rcf)

set -u
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root" || exit 1

fail=0
run() {
    name=$1; shift
    printf '== %s\n' "$name"
    if "$@"; then
        printf '   PASS\n'
    else
        printf '   FAIL\n'
        fail=1
    fi
}

run "build (emu + rom)"      make -s
run "unit tests (191)"       make -s test
run "generator tests (asm)"  make -s rom-test
run "boot acceptance (45)"   make -s acceptance
run "byte-identical ROM"     make -s verify-rom

# Locate Arculator without pretending it exists.
arc=""
for p in "${ARCULATOR:-}" /tmp/arculator/src/arculator "$(command -v arculator 2>/dev/null)"; do
    if [ -n "$p" ] && [ -x "$p" ]; then arc=$p; break; fi
done

printf '== visual boot (R200-I04)\n'
if [ -n "$arc" ]; then
    printf '   SKIP: Arculator found at %s but automated visual boot is not\n' "$arc"
    printf '         implemented; capture R200-I04 manually.\n'
else
    printf '   SKIP: Arculator not found; visual RCF not run (R200-I04).\n'
fi

printf '\n'
if [ "$fail" -eq 0 ]; then
    printf 'RCF (non-visual determinism): PASS\n'
else
    printf 'RCF (non-visual determinism): FAIL\n'
fi
exit "$fail"
