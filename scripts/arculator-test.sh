#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# arculator-test.sh - boot synthrom200 headless in Arculator and check it
#
# Run from the synthrom200 repository root:   sh scripts/arculator-test.sh [seconds]
# Needs (Debian/Ubuntu): git build-essential autoconf automake libtool
#   libsdl2-dev libwxgtk3.2-dev zlib1g-dev xvfb xdotool imagemagick python3
#   python3-pil
#
# What it does:
#   1. builds roms/synthrom200 (make rom);
#   2. clones Arculator (pinned commit) into .arculator/, adds a small test hook
#      (ARC_TRACE=1: log PC/mode every emulated second and dump the
#      words at physical 0x100-0x1FF and 0x540-0x67F, where the boot leaves a
#      few results),
#      and builds it;
#      The hook also dumps the prompt's line buffer (logical 0x4000), the
#      error block (logical 0x1A00) and the *HELP name count (logical 0x3A8);
#      logical L is physical L + 0x8000, all moved up once the kernel has put
#      the screen at the start of RAM.  A second patch flushes floppy
#      image writes at once, so a killed emulator loses none of them.  A third
#      one connects a printer, which Arculator does not have: ARC_PRINTER is the
#      file that gets what is printed, and after ARC_PRINTER_STOP characters, if
#      that is set, it is out of paper and stays busy.  And serial6551.c is the
#      serial port, which Arculator does not have either.
#   3. boots the ROM as a 1 MB, 2 MB and 4 MB A3000 under Xvfb, captures the
#      emulator window, and diffs the markers against
#      scripts/arculator-markers.expected: ADFS is the filing system.  (Until December 2026 the ROM tested its SWIs
#      at every start and left what it found there; programs.py in camp/ does
#      that now.)
#   4. checks that the displayed picture matches screen memory (the
#      start of RAM, 640x256 1bpp) line for line, so nothing overlays the text;
#   5. types HEAP (Shift held) + Return: the line buffer must hold "HEAP" and
#      the error number must be 6 (Unknown command); then types help +
#      Return: *HELP must list the 4 things it tells about.
# Exit status is non-zero if any marker differs, the screen is blank, or a
# typed command does not behave as above.
# The pixel check only catches a blank screen; look at the PNGs as well.
# Note: the hook prints Arculator's internal PC, which is the real address + 4.
set -eu

secs=${1:-25}
root=$(pwd)
arc=$root/.arculator
out=$root/arculator-out
# A copy: the original (github.com/sarah-walker-pcem/arculator) stopped being
# publicly readable in December 2026.  The commit hash fixes the source, so any
# repository that has this commit will do.
ARC_REPO=https://github.com/telperion2025/arculator
ARC_COMMIT=03685ef4f2487e337731832e580357e0e883439d
mkdir -p "$out"

make -s rom

HOOK_VERSION=8
if [ ! -x "$arc/arculator" ] || [ "$(cat "$arc/.synthrom200-hook" 2>/dev/null)" != "$HOOK_VERSION" ]; then
    rm -rf "$arc"
    git clone -q "$ARC_REPO" "$arc"
    git -C "$arc" checkout -q --detach "$ARC_COMMIT"
    if [ "$(git -C "$arc" rev-parse HEAD)" != "$ARC_COMMIT" ]; then
        echo "FAIL: $ARC_REPO did not give commit $ARC_COMMIT" >&2; exit 1
    fi
    python3 - "$arc/src/main.c" scripts/serial6551.c <<'EOF'
import sys
p = sys.argv[1]; s = open(p, newline='').read()
nl = '\r\n' if '\r\n' in s else '\n'
hook = '''	frameco++;
	{ /* synthrom200 test hook */
		static int tr_n = 0; extern uint32_t *ram;
		if (getenv("ARC_TRACE") && ++tr_n % 100 == 0) {
			/* where the start of RAM is now: with the page of logical 0 */
			extern uint8_t *mempoint[0x4000]; int o;
			uint32_t *low = (uint32_t *)(mempoint[0] - 0x8000);
			if (low < ram || low > ram + 0x20000) low = ram;
			fprintf(stderr, "trace t=%ds pc=%08x mode=%d\\n", tr_n / 100, armregs[15] & 0x3fffffc, armregs[15] & 3);
			for (o = 0x100; o < 0x200; o += 4) fprintf(stderr, "marker[%02x]=%08x\\n", o, low[o >> 2]);
			for (o = 0x540; o < 0x680; o += 4) fprintf(stderr, "marker[%03x]=%08x\\n", o, low[o >> 2]);
			fprintf(stderr, "state: help=%x errno=%x\\n", low[0x83A8 >> 2], low[0x9A00 >> 2]);
			if (getenv("ARC_SCRDUMP")) { FILE *sf = fopen(getenv("ARC_SCRDUMP"), "wb");
				if (sf) { fwrite((const uint8_t *)ram + (low == ram ? 0x30000 : 0), 1, 0x5000, sf); fclose(sf); } }
			fprintf(stderr, "linebuf:");
			for (o = 0; o < 16; o++) fprintf(stderr, " %02x", ((const uint8_t *)low)[0xC000 + o]);
			fprintf(stderr, "\\n");
			fflush(stderr);
		}
	}
'''.replace('\n', nl)
s = s.replace('\tframeco++;' + nl, hook, 1)
s = s.replace('#include "arc.h"', '#include "arc.h"' + nl + '#include "arm.h"', 1)
if '#include <stdlib.h>' not in s:
    s = '#include <stdlib.h>' + nl + s
open(p, 'w', newline='').write(s)
# flush floppy writes at once, so an image read after the emulator is killed
# holds everything the ROM wrote (stdio would otherwise lose the last buffer)
p = p.replace('main.c', 'disc_adf.c'); s = open(p, newline='').read()
a = 'track *  adf[drive].sectors * adf[drive].size, SEEK_SET);'
i = s.index(a); i = s.index('}', s.index('}', s.index('fwrite', i)) + 1)  # end of adf_writeback
s = s[:i] + '\tfflush(adf[drive].f);' + nl + s[i:]
open(p, 'w', newline='').write(s)
# the printer: it takes a character at the strobe, bit 4 of latch B, is busy for
# 1 ms and then acknowledges
p = p.replace('disc_adf.c', 'printer.c'); s = open(p, newline='').read()
s = '#include <stdio.h>' + nl + '#include <stdlib.h>' + nl + s + '''
static emu_timer_t printer_timer;
static uint8_t printer_byte, printer_latch;
static int printer_count;
static void printer_done(void *p)
{
	(void)p;
	printer_set_busy(0);
	printer_set_ack(0);
	printer_set_ack(1);
}
void printer_strobe(uint8_t val)
{
	static FILE *f;
	const char *name = getenv("ARC_PRINTER"), *stop = getenv("ARC_PRINTER_STOP");
	int was = printer_latch;
	printer_latch = val;
	if (!name || !(val & 0x10) || (was & 0x10) || printer_busy)
		return;
	if (!f) {
		f = fopen(name, "wb");
		if (!f) return;
		timer_add(&printer_timer, printer_done, NULL, 0);
	}
	fputc(printer_byte, f);
	fflush(f);
	printer_set_busy(1);
	if (!stop || ++printer_count < atoi(stop))
		timer_set_delay_u64(&printer_timer, 1000 * TIMER_USEC);
}
'''.replace('\n', nl)
i = s.index('{', s.index('void printer_data_write(uint8_t val)' + nl)) + 1
s = s[:i] + nl + '\tprinter_byte = val;' + s[i:]
s = s.replace('static int printer_irq_pending;', 'static int printer_irq_pending;' + nl + 'static uint8_t printer_byte;', 1)
s += open(sys.argv[2]).read().replace('\n', nl)
open(p, 'w', newline='').write(s)
p = p.replace('printer.c', 'mem.c'); s = open(p, newline='').read()
n = s.count('wd1770_writelatch_b(v);')
s = s.replace('wd1770_writelatch_b(v);', 'wd1770_writelatch_b(v); printer_strobe(v);')
s = s.replace('#include "printer.h"', '#include "printer.h"' + nl + 'void printer_strobe(uint8_t val);', 1)
s = s.replace('#include "printer.h"', '#include "printer.h"' + nl + 'int serial_read(uint32_t a);' + nl
              + 'void serial_write(uint32_t a, uint32_t v);', 1)
port = 'case 3: /*Serial*/' + nl + '\t\t\t'
m = s.count(port + 'return')
for old, new in ('return 0xFF;', 'return serial_read(a);'), ('return 0xFFFF;', 'return serial_read(a);'), \
                ('return;', 'serial_write(a, v);' + nl + '\t\t\treturn;'):
    s = s.replace(port + old, port + new)
if n != 2 or m != 4 or s.count(port + 'return serial_read(a);') != 2: sys.exit('mem.c has changed')
open(p, 'w', newline='').write(s)
EOF
    (cd "$arc" && autoreconf -fi >/dev/null 2>&1 &&
     ./configure --enable-release-build --disable-podules \
         CFLAGS='-O2 -DSO_EXT=\".so\"' >"$out/arculator-build.log" 2>&1 &&
     make -j"$(nproc)" >>"$out/arculator-build.log" 2>&1 &&
     echo "$HOOK_VERSION" > .synthrom200-hook) ||
        { echo "Arculator build failed; see $out/arculator-build.log"; exit 2; }
fi

# An expansion card for scripts/camp/programs.py: only a machine that names it
# in its configuration has it.
mkdir -p "$arc/podules/testcard"
cc -O2 -Wall -shared -fPIC -I"$arc/src" -o "$arc/podules/testcard/testcard.so" scripts/testcard.c

rm -f "$arc"/roms/riscos200/*[!t]   # keep roms.txt, drop old images
cp roms/synthrom200 "$arc/roms/riscos200/synthrom200"
for m in 1024 2048 4096; do
    cat > "$arc/configs/synth200_${m}k.cfg" <<EOF
machine = a3000
cpu_type = 0
memc_type = 1
mem_size = $m
rom_set = riscos200
monitor_type = standard
fdc_type = 0
support_rom_enabled = 0
renderer_driver = software
EOF
    # start at the prompt, not in the desktop
    python3 -c 'import sys; sys.path.insert(0, "scripts/camp"); import camp
camp.write_cmos(sys.argv[1])' "synth200_${m}k"
done

fail=0
for m in 1024 2048 4096; do
    cfg=synth200_${m}k
    log=$out/$cfg.log
    export DISPLAY=:97 SDL_AUDIODRIVER=dummy ARC_TRACE=1 ARC_SCRDUMP="$out/$cfg.screen"
    Xvfb :97 -screen 0 1024x768x24 >/dev/null 2>&1 & X=$!
    sleep 1
    (cd "$arc" && exec ./arculator "$cfg") 2>"$log" >/dev/null & A=$!
    sleep "$secs"
    w=$(xdotool search --name 'Arculator v2' | head -1)
    import -window "$w" "$out/$cfg.png"
    sleep 1
    last=$(grep -c '^trace' "$log")   # markers are taken before typing
    # Arculator polls host keys every 10 ms: hold each key long enough.
    tap() { xdotool keydown "$1"; sleep 0.1; xdotool keyup "$1"; sleep 0.1; }
    xdotool windowfocus --sync "$w"
    xdotool keydown Shift_L; sleep 0.3
    for k in h e a p; do tap $k; done
    xdotool keyup Shift_L; sleep 0.3
    tap Return; sleep 2
    n_heap=$(grep -c '^linebuf:' "$log")
    for k in h e l p; do tap $k; done
    tap Return; sleep 2
    import -window "$w" "$out/$cfg-typed.png"
    kill -9 $A; kill $X; wait 2>/dev/null || true

    typed=$(grep '^linebuf:' "$log" | sed -n "${n_heap}p" | cut -d' ' -f2-6)
    # the first command looks for a disc, which takes a moment: the last state
    heap_err=$(grep '^state:' "$log" | tail -1 | sed 's/.*errno=//')
    help_n=$(grep '^state:' "$log" | tail -1 | sed 's/.*help=\([0-9a-f]*\).*/\1/')
    awk -v n="$last" '/^trace/{c++} c==n && /^marker/' "$log" > "$out/$cfg.markers"
    ndiff=$(diff scripts/arculator-markers.expected "$out/$cfg.markers" | grep -c '^<' || true)
    mean=$(convert "$out/$cfg.png" -format '%[fx:mean]' info:)
    nonblack=$(convert "$out/$cfg.png" -threshold 1% -format '%[fx:mean*w*h]' info:)

    echo "== $cfg ($secs s emulated)"
    grep '^trace' "$log" | tail -3 | sed 's/^/   /'
    echo "   markers differing from expected: $ndiff / $(wc -l < scripts/arculator-markers.expected)"
    echo "   lit pixels in window: $nonblack (mean $mean)"
    # Display vs screen memory (both 1bpp; the window is line-doubled).  The
    # text cursor, the last line of a character, may be on in only one of them.
    disp=$(python3 - "$out/$cfg-typed.png" "$out/$cfg.screen" <<'PY'
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert('L'); ram = open(sys.argv[2], 'rb').read()
bad = []
for y in range(256):
    row = [sum((im.getpixel((x * 8 + b, 2 * y)) > 128) << b for b in range(8)) for x in range(80)]
    diff = [(a, b) for a, b in zip(row, ram[y * 80:]) if a != b]
    if diff and not (y % 8 == 7 and len(diff) == 1 and set(diff[0]) == {0, 255}): bad.append(y)
print(len(bad))
PY
)
    echo "   display lines differing from screen memory: $disp (expect 0)"
    [ "$disp" = "0" ] || fail=1
    echo "   typed HEAP: line buffer $typed (expect 48 45 41 50 00), error $heap_err (expect 6)"
    echo "   typed help: $help_n names listed (expect 4)"
    [ "$typed" = "48 45 41 50 00" ] || fail=1
    [ "$heap_err" = "6" ] || {
        fail=1
        echo "   error number at each second:" $(grep '^state:' "$log" | sed 's/.*errno=//' | tail -12)
        echo "   screen:"
        python3 -c 'import sys; sys.path.insert(0, "scripts/camp"); import camp
print("\n".join("   |" + r for r in camp.screen_text(sys.argv[1]) if r))' "$out/$cfg-typed.png" || true
    }
    [ "$help_n" = "4" ] || fail=1
    [ "$ndiff" -eq 0 ] || fail=1
    [ "${nonblack%.*}" -gt 50 ] || fail=1
done

echo "screenshots and logs: $out/"
[ $fail -eq 0 ] && echo "ARCULATOR: PASS" || echo "ARCULATOR: FAIL"
exit $fail
