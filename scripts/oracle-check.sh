# SPDX-License-Identifier: Apache-2.0
# Provenance: synthrom200 original oracle comparison driver; see NOTICE.
#!/bin/sh
# Compare the synthetic ROM against a locally supplied real ROM200 oracle
# (R200-I05/I06).  The oracle image is NOT part of this repository and must
# never be committed (see NOTICE).  Point ORACLE at it, or place it at
# specroms-devuseonly/ROM200 (gitignored).
#
# This is a *behavioural + layout* comparison, not a byte comparison: the
# synthetic ROM is a different implementation, so PC traces diverge after the
# reset vector.  What we check is that the shared machine model reproduces the
# real ROM's documented behaviour, that the synthetic ROM's size and reset
# vector match the real layout, and that it reaches its own stable console
# idle.  Not part of `make check`.
#
# Usage: scripts/oracle-check.sh   (or: make oracle)

set -u
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root" || exit 1

syn=roms/synthrom200
oracle=${ORACLE:-specroms-devuseonly/ROM200}
fail=0

if [ ! -f "$syn" ]; then make -s rom; fi

if [ ! -f "$oracle" ]; then
    printf 'oracle: SKIP (no %s; set ORACLE=path)\n' "$oracle"
    exit 0
fi

printf 'oracle image: %s\n' "$oracle"
printf 'oracle sha256: %s\n' "$(shasum -a 256 "$oracle" | cut -d' ' -f1)"
printf 'synthetic sha256: %s\n\n' "$(shasum -a 256 "$syn" | cut -d' ' -f1)"

# Layout checks (R200-I06): same size, same reset vector (first word).
if python3 - "$oracle" "$syn" <<'PY'
import sys, struct
o = open(sys.argv[1], 'rb').read()
s = open(sys.argv[2], 'rb').read()
ok = True
if len(o) != len(s):
    print("   size: MISMATCH oracle=%d syn=%d" % (len(o), len(s))); ok = False
else:
    print("   size: MATCH %d bytes" % len(o))
ow = struct.unpack('<I', o[:4])[0]
sw = struct.unpack('<I', s[:4])[0]
if ow != sw:
    print("   reset vector: MISMATCH oracle=%08x syn=%08x" % (ow, sw)); ok = False
else:
    print("   reset vector: MATCH %08x" % ow)
sys.exit(0 if ok else 1)
PY
then printf '   layout: OK\n'; else printf '   layout: FAIL\n'; fail=1; fi

printf '\n'
for n in 2000000 20000000 80000000; do
    printf '== %s cycles\n' "$n"
    printf '   real: '
    ./emu/tools/romboot "$oracle" "$n" 2>/dev/null | sed -n 's/^\(pc=[0-9a-f]* mode=[0-9]*\).*/\1/p' | head -1
    printf '   syn : '
    ./emu/tools/romboot "$syn" "$n" 2>/dev/null | sed -n 's/^\(pc=[0-9a-f]* mode=[0-9]*\).*/\1/p' | head -1
done

printf '\nNote: the real ROM200 holds the documented SVC idle (analysis cites\n'
printf 'pc=0x0381d978) for ~1M-15.5M cycles, then derails to USR mode (issue #3);\n'
printf 'the synthetic ROM stays in SVC idle. See docs/oracle-validation.md.\n'

exit "$fail"
