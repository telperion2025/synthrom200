# SPDX-License-Identifier: Apache-2.0
# Provenance: synthrom200 original clean-room ROM generator; see NOTICE.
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
passed=0
check() { # name condition...
    name=$1; shift
    if "$@"; then
        echo "  ok $name"
        passed=$((passed+1))
    else
        echo "  FAIL $name"
        failed=$((failed+1))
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
check "stable SVC idle 100M-150M"  sh -c "printf '%s\\n' \"$out100\" | grep -q 'pc=0381.*mode=3' && printf '%s\\n' \"$out150\" | grep -q 'pc=0381.*mode=3'"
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
# Same boot, same frame, only difference is the typed 'a' (robust echo test:
# the old '*help' comparison was sensitive to unrelated screen content).
outbase=$(./emu/tools/sophie "$rom" 1500 --ppm "$tmpdir/base.ppm")
nbase=$(printf '%s\n' "$outbase" | sed -n 's/.*nonblack=\([0-9]*\).*/\1/p')
check "keyboard echo changes screen" test -n "$nb_keys" -a -n "$nbase" -a "$nb_keys" -gt "$nbase"

# Backlog probes B04/B05/C03 (RAM markers written by the boot probe block):
#   marker[100]=00000101 escape set/read/clear, [104]=000004d2 ReadUnsigned
#   "1234", [10c]=[110]=000004d2 clamped bad bases, [114]=0387xxxx
#   ReadSysInfo 9 string ptr, [118]=0 reason 0, [11c]=00000009 palette
#   byte 160 roundtrip.
markers=$(./emu/tools/romboot "$rom" 5000000 --markers)
check "B04 escape flag set/read/clear" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[100\]=00000101'"
check "B05 ReadUnsigned 1234"          sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[104\]=000004d2'"
check "B05 bad bases clamped"          sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[10c\]=000004d2' && printf '%s\n' \"$markers\" | grep -q 'marker\[110\]=000004d2'"
check "B05 ReadSysInfo 9 + reason 0"   sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[114\]=0387' && printf '%s\n' \"$markers\" | grep -q 'marker\[118\]=00000000'"
check "C03 palette byte 160 roundtrip" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[11c\]=00000009'"
check "B04 tail ReadEscapeState + carry mirror" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[120\]=00000001' && printf '%s\n' \"$markers\" | grep -q 'marker\[124\]=00000001'"
check "B04 tail IntOff/IntOn mask" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[128\]=00000001' && printf '%s\n' \"$markers\" | grep -q 'marker\[12c\]=00000000'"
check "B05 tail R0 flag bits"        sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[130\]=0000000a' && printf '%s\n' \"$markers\" | grep -q 'marker\[134\]=4000000a' && printf '%s\n' \"$markers\" | grep -q 'marker\[138\]=8000000a'"
check "C03 tail palette 161/162/163" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[13c\]=00000000' && printf '%s\n' \"$markers\" | grep -q 'marker\[140\]=00000f00' && printf '%s\n' \"$markers\" | grep -q 'marker\[144\]=00000f00'"
check "C03 tail CMOS moved to 164/165" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[148\]=00000055'"
check "H07 stub *DESKTOP sets desktop flag" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[150\]=00000001'"
check "G03 *SET var via OS_ReadVarVal"  sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[154\]=0000002a'"
check "G04 *ERROR raises error"          sh -c "b=\$(printf '%s\n' \"$markers\" | sed -n 's/.*marker\[15c\]=\([0-9a-f]*\).*/\1/p'); a=\$(printf '%s\n' \"$markers\" | sed -n 's/.*marker\[160\]=\([0-9a-f]*\).*/\1/p'); test -n \"\$b\" -a -n \"\$a\" -a \$(printf '%d' 0x\$a) -gt \$(printf '%d' 0x\$b)"
#   G04: *IF/*ELSE/*ENDIF gate *ERROR; error-raise counter deltas at
#   markers 1e4(before)/1e8(IF 0)/1ec(IF 1)/1f0(ELSE).
check "G04 *SET sanity (CNDY=9)"   sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1e4\]=00000009'"
check "G04 *IF 0 skips command"    sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1e8\]=00000000'"
check "G04 *IF 1 runs command"     sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1ec\]=00000007'"
check "G04 *ELSE runs command"     sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1f0\]=00000008'"
#   D05: event dispatch.  OS_Byte 14 enable + OS_GenerateEvent (SWI 34)
#   increments the counter; OS_Byte 13 disable suppresses it.
check "D05 event generate enabled" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1f8\]=00000001'"
check "D05 event generate disabled" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1fc\]=00000001' && printf '%s\n' \"$markers\" | grep -q 'marker\[1f4\]=00000000'"
#   G01: a variable set by *SET survives after the command buffer is reused.
check "G01 variable persists across commands" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1e0\]=00000037'"
check "G01 <Var> expansion (*SET EW <EV>)" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1d8\]=0000002a'"
check "G01 | escape keeps < literal" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1d4\]=00000000'"

# R200-C02: numbered-mode geometry, screen banks and banked drawing.
#   [540]=initial mode 0, [544]=mode 13, [548]=columns 40, [54c]=bytes/row
#   320, [550]=depth shift 3, [554]=screen size 0x14000, [558]=x pixels 320.
#   [55c]/[568]=old banks 0, [560]/[56c]=selected banks 2,
#   [564]=bank-2 screen base 0x0204a000, [570]='A' row 0 written into bank 2,
#   [574]/[578]=invalid bank rejected (still 2), [57c]=restored mode 0.
check "C02 VDU 22 selects mode 13"       sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[544\]=0000000d'"
check "C02 mode 13 columns"              sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[548\]=00000028'"
check "C02 mode 13 bytes per row"        sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[54c\]=00000140'"
check "C02 mode 13 colour depth"         sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[550\]=00000003'"
check "C02 mode 13 screen size"          sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[554\]=00014000'"
check "C02 mode 13 x pixels"             sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[558\]=00000140'"
check "C02 8bpp glyph rendering"         sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[580\]=01010000'"
check "C02 OS_Byte 112 returns old bank" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[55c\]=00000000'"
check "C02 OS_Byte 250 reads VDU bank"   sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[560\]=00000002'"
check "C02 bank 2 screen base"           sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[564\]=0204a000'"
check "C02 OS_Byte 113 returns old bank" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[568\]=00000000'"
check "C02 OS_Byte 251 reads display bank" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[56c\]=00000002'"
check "C02 text drawn into selected bank" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[570\]=0000001c'"
check "C02 invalid bank rejected"        sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[574\]=00000002' && printf '%s\n' \"$markers\" | grep -q 'marker\[578\]=00000002'"
check "C02 mode restored to 0"           sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[57c\]=00000000'"
check "C02 display bank programmed in MEMC" sh -c "printf '%s\n' \"$markers\" | grep -q 'vidstart=00040000'"
# R200-F10: *DIR/*LIB command dispatch (no disc needed) selects root sector 2.
check "F10 *DIR command selects CSD root"  sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[588\]=00000002'"
check "F10 *LIB command selects root"      sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[58c\]=00000002'"
# R200-F04: ADFS is mounted early (mount table published before the prompt).
check "F04 ADFS registered in mount table" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[5b4\]=00000002'"
check "F04 ADFS select succeeds"           sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[5b8\]=00000001'"
check "F04 ADFS is the active filing system" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[5bc\]=00000003'"

# A disc-backed run proves the early mount can actually read the ADFS map.
discimg="$tmpdir/blank.adl"
if [ -x ./emu/tools/mkadfs ]; then
    ./emu/tools/mkadfs "$discimg" TESTDISC >/dev/null 2>&1
    discmarkers=$(./emu/tools/romboot "$rom" 45000000 --disc 0="$discimg" --markers)
    check "F04 ADFS map read from attached disc" sh -c "f=\$(printf '%s\n' \"$discmarkers\" | sed -n 's/.*marker\[5c8\]=\([0-9a-f]*\).*/\1/p'); test -n \"\$f\" -a \"\$f\" != 00000000"
    check "F04 ADFS remains active with disc" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[5bc\]=00000003'"
    check "F04 ADFS mkdir succeeds" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[5e0\]=00000001'"
    check "F04 ADFS resolve finds created dir" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[5e4\]=00000001'"
    check "F04 ADFS created dir sector" sh -c "f=\$(printf '%s\n' \"$discmarkers\" | sed -n 's/.*marker\[5e8\]=\([0-9a-f]*\).*/\1/p'); test -n \"\$f\" -a \"\$f\" != 00000000"
    check "F04 ADFS root resolve control" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[5ec\]=00000001' && printf '%s\n' \"$discmarkers\" | grep -q 'marker\[5f0\]=00000002'"
    check "F04 OS_File 8 creates through FS dispatch" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[5f8\]=00000001'"
    check "F04 OS_File 8 returns through SWI epilogue" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[5fc\]=000000aa'"
    check "F04 OS_File 0 reports created directory (type 2)" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[600\]=00000001' && printf '%s\n' \"$discmarkers\" | grep -q 'marker\[604\]=00000002'"
    check "F04 *CDIR returns through CLI" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[608\]=000000aa'"
    check "F04 *CDIR creates readable directory" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[60c\]=00000001' && printf '%s\n' \"$discmarkers\" | grep -q 'marker\[610\]=00000002'"
    check "F04 OS_File 1 saves a file" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[614\]=00000001'"
    check "F04 OS_File 0 sees saved file info" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[618\]=00000001' && printf '%s\n' \"$discmarkers\" | grep -q 'marker\[61c\]=00000001' && printf '%s\n' \"$discmarkers\" | grep -q 'marker\[620\]=00000008'"
    check "F04 OS_File 6 deletes the file" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[624\]=00000001' && printf '%s\n' \"$discmarkers\" | grep -q 'marker\[62c\]=00000001'"
    check "F04 deleted file is gone" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[628\]=00000000'"
    check "F04 map allocates after delete" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[630\]=00000001' && printf '%s\n' \"$discmarkers\" | grep -q 'marker\[634\]=00000001'"
    check "F04 *RENAME returns through CLI" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[63c\]=00000001'"
    check "F04 rename removes old name" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[640\]=00000000'"
    check "F04 rename creates new name" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[644\]=00000001'"
    check "F04 *DIR named changes CSD" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[64c\]=000000aa'; c=\$(printf '%s\n' \"$discmarkers\" | sed -n 's/.*marker\[650\]=\([0-9a-f]*\).*/\1/p'); test -n \"\$c\" -a \"\$c\" != 00000000 -a \"\$c\" != 00000002"
    check "F04 named directory resolves" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[668\]=00000001'"
    check "F04 save inside CSD succeeds" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[654\]=00000001'"
    check "F04 CSD-relative file resolves" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[658\]=00000001'"
    check "F04 nested CSD path resolves" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[660\]=00000001'"
    check "F04 OS_File 7 appends" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[664\]=00000001' && printf '%s\n' \"$discmarkers\" | grep -q 'marker\[66c\]=00000001'"
    check "F04 append updates length" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[670\]=00000018'"
    check "F04 appended bytes read back" sh -c "printf '%s\n' \"$discmarkers\" | grep -q 'marker\[678\]=00000001'"
fi

# Backlog probe A05 (vector claim/release/add-to-vector on spare vector 0x10):
#   marker[170]=original word at 0x10, [174]=claim result, [178]=word after
#   claim, [17c]=release result, [180]=word after release, [184]=chain count.
check "A05 OS_Claim succeeds"            sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[174\]=00000001'"
check "A05 claim installs new vector word" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[178\]=eae1bffa'"
check "A05 OS_Release succeeds"          sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[17c\]=00000001'"
check "A05 release restores original word" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[180\]=00000000'"
check "A05 OS_AddToVector bumps chain count" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[184\]=00000001'"

# Backlog probe B02 (OS_Word 1 write VDU var, 11 read palette, 12 write
# palette; scratch block at 0x1E00):
#   marker[188]=VDU var 25 roundtrip via OS_Word 1 + OS_Word 0,
#   [18c]=OS_Word 11 packed physical/red/green/blue, [190]=palette[5] word.
check "B02 OS_Word 1 write + OS_Word 0 readback VDU var" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[188\]=00000400'"
check "B02 OS_Word 11 read palette entry" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[18c\]=0c0b0a05'"
check "B02 OS_Word 12 write palette entry" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[190\]=00000cba'"
#   D03: OS_Word 21 mouse driver (set position 100,50; read state/active).
check "D03 OS_Word 21 set/read x"      sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1c0\]=00000064'"
check "D03 OS_Word 21 set/read y"      sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1c4\]=00000032'"
check "D03 OS_Word 21 read buttons"    sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1c8\]=00000000'"
check "D03 OS_Word 21 read active"     sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1cc\]=00000001'"
check "D03 OS_Word 21 set active"      sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1d0\]=00000000'"
#   D03/I01: mouse buttons sourced from the IOC synthetic register.
markers_mouse=$(./emu/tools/romboot "$rom" 5000000 --markers --mouse 5)
check "D03 OS_Word 21 buttons from IOC" sh -c "printf '%s\n' \"$markers_mouse\" | grep -q 'marker\[1c8\]=00000005'"

# Backlog probe A06 (OS_ChangeEnvironment, SWI &40; env table at 0x17A0):
#   marker[194]=error handler readback after set, [198]=old handler returned
#   on set, [19c]=memory limit after set+read (reason 0).
check "A06 OS_ChangeEnvironment sets error handler"          sh -c "h=\$(printf '%s\n' \"$markers\" | sed -n 's/.*marker\[194\]=\\([0-9a-f]*\\).*/\\1/p'); o=\$(printf '%s\n' \"$markers\" | sed -n 's/.*marker\[198\]=\\([0-9a-f]*\\).*/\\1/p'); test -n \"\$h\" -a \"\$h\" != 00000000 -a \"\$o\" = 00000000"
check "A06 error handler invoked on raise" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[158\]=00000001' && printf '%s\n' \"$markers\" | grep -q 'marker\[16c\]=00001a00'"
check "A06 OS_ChangeEnvironment memory limit reason 0" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[19c\]=00200000'"

# Backlog probe B07 (OS_CallAfter, SWI &3B; event list at logical 0x1840):
#   marker[164]=registered count, [168]=stub fired count, [108]=R12 value.
check "B07 OS_CallAfter registers ticker event" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[164\]=00000003'"
check "B07 OS_CallEvery repeats (fired > 1)" sh -c "f=\$(printf '%s\n' \"$markers\" | sed -n 's/.*marker\[1a4\]=\\([0-9a-f]*\\).*/\\1/p'); test -n \"\$f\" -a \$(printf '%d' 0x\$f) -gt 1"
check "B07 CallEvery R12 value" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1a8\]=00009abc'"
check "B07 OS_RemoveTickerEvent removes event" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1a0\]=00000001'"

# Backlog probe A06 tail (escape handler, env slot 9 at 0x180C):
#   marker[1ac]=escape handler call count, [1b0]=R12 workspace value.
check "A06 escape handler invoked on dispatch" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1ac\]=00000001' && printf '%s\n' \"$markers\" | grep -q 'marker\[1b0\]=0000002a'"

# Backlog probe A02 stage 1 (workspace relocation fixup): descriptor entry
# {0x020001B8, ROM+0x70400, flags=1} -> relocated to physical 0x02070400.
check "A02 relocate_ws ROM->DRAM pointer fixup" sh -c "printf '%s\n' \"$markers\" | grep -q 'marker\[1bc\]=02070400'"
check "B07 ticker event fires with R12 value" sh -c "f=\$(printf '%s\n' \"$markers\" | sed -n 's/.*marker\[168\]=\\([0-9a-f]*\\).*/\\1/p'); v=\$(printf '%s\n' \"$markers\" | sed -n 's/.*marker\[108\]=\\([0-9a-f]*\\).*/\\1/p'); test -n \"\$f\" -a \$(printf '%d' 0x\$f) -ge 1 -a \"\$v\" = 00001234"

# E04: ESC aborts the prompt line - after ESC+'a'+CR the machine must still
# be in the stable SVC idle loop inside the ROM (no derail, no halt).
outesc=$(./emu/tools/sophie "$rom" 1500 --keys "$(printf '\\033a\\n')" --keys-at 800)
check "E04 escape aborts prompt line (stable SVC)" sh -c "printf '%s\n' \"$outesc\" | grep -q 'mode=3' && printf '%s\n' \"$outesc\" | grep -q 'pc=0381'"

if [ "$failed" -eq 0 ]; then
    echo "boot-acceptance: $passed passed, 0 failed"
else
    echo "boot-acceptance: $passed passed, $failed failed"
fi
exit "$failed"
