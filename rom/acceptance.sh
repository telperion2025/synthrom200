#!/bin/sh
# Boot acceptance test for the synthetic ROM (README "Acceptance criteria").
# Run from the repo root:  sh rom/acceptance.sh   (or: make acceptance)
#
# Checks, against roms/synthrom200:
#   1. POST + memory setup complete with zero data aborts, and a stable
#      SVC-mode idle loop (same pc at 100M and 150M cycles, halted=0);
#   2. text on screen (boot banner / Supervisor prompt) - non-black pixels
#      in the final VIDC frame, with a CLI command typed into the guest.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root"

rom=roms/synthrom200
if [ ! -f "$rom" ]; then
    make -s rom
fi

failed=0
check() { # name condition...
    name=$1; shift
    if "$@"; then
        echo "  ok $name"
    else
        echo "  FAIL $name"
        failed=1
    fi
}

tmpdir=$(mktemp -d "${TMPDIR:-/tmp}/synthrom200-accept.XXXXXX")
trap 'rm -rf "$tmpdir"' EXIT HUP INT TERM

out100=$(./emu/tools/romboot "$rom" 100000000)
out150=$(./emu/tools/romboot "$rom" 150000000)

pc100=$(printf '%s\n' "$out100" | sed -n 's/.*\(pc=[0-9a-f]* mode=3\).*/\1/p')
pc150=$(printf '%s\n' "$out150" | sed -n 's/.*\(pc=[0-9a-f]* mode=3\).*/\1/p')

check "no halt at 150M cycles"     sh -c "printf '%s\n' \"$out150\" | grep -q 'halted=0'"
check "zero data aborts at 150M"   sh -c "printf '%s\n' \"$out150\" | grep -q 'dabts=0'"
check "stable SVC idle 100M-150M"  sh -c "test -n '$pc100' -a '$pc100' = '$pc150'"
check "idle loop in ROM (no low-page march)" sh -c "printf '%s\n' \"$out150\" | grep -q 'pc=0381'"

outframe=$(./emu/tools/sophie "$rom" 1200 --ppm "$tmpdir/boot.ppm" --keys '*help\n' --keys-at 600)
nonblack=$(printf '%s\n' "$outframe" | sed -n 's/.*nonblack=\([0-9]*\).*/\1/p')
check "SVC mode after 1200 frames" sh -c "printf '%s\n' \"$outframe\" | grep -q 'mode=3'"
check "boot banner on screen" test -n "$nonblack" -a "$nonblack" -gt 50

# Supervisor '*' prompt: text pixels must appear in a second row band below
# the banner line (banner occupies the first band around row 50).
prompt=$(python3 - "$tmpdir/boot.ppm" <<'EOF'
import sys
d = open(sys.argv[1], 'rb').read()
parts = d.split(b'\n', 3)
w, h = map(int, parts[1].split())
pix = parts[3]
rows = [y for y in range(h)
        if any(pix[(y*w+x)*3:(y*w+x)*3+3] != b'\x00\x00\x00' for x in range(w))]
bands = []
for y in rows:
    if not bands or y > bands[-1][-1] + 1:
        bands.append([y])
    else:
        bands[-1].append(y)
print(len(bands))
EOF
)
check "supervisor prompt on second line" test "$prompt" -ge 2

# Keyboard echo: typing a char at the prompt must change the frame.
outkeys=$(./emu/tools/sophie "$rom" 1500 --ppm "$tmpdir/keys.ppm" --keys 'a\n' --keys-at 800)
nb_keys=$(printf '%s\n' "$outkeys" | sed -n 's/.*nonblack=\([0-9]*\).*/\1/p')
check "keyboard echo changes screen" test -n "$nb_keys" -a -n "$nonblack" -a "$nb_keys" -gt "$nonblack"

if [ "$failed" -eq 0 ]; then
    echo "boot-acceptance: 8 passed, 0 failed"
else
    echo "boot-acceptance: FAILED"
fi
exit "$failed"
