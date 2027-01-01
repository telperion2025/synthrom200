#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Compiles the C code of the ROM for the ARM2 and writes it as image.inc,
# which mksynthrom.c includes, so that building the ROM needs no ARM compiler.
#
#   sh rom/c/build.sh [output]
#
# What need not be fast is made small: the ROM is almost full.  The C library, the
# floating point emulator and the network modules (../../econet) are packed: pack.c.
#
# Later compilers cannot make code for the ARM2 any more: compiler.sh gets the
# right one.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
out=${1:-$here/image.inc}
gcc=$here/../../.armgcc/usr
[ -n "${CC:-}" ] || {
    sh "$here/compiler.sh"
    export LD_LIBRARY_PATH="$gcc/lib/x86_64-linux-gnu"
    CC="$gcc/bin/arm-none-eabi-gcc -B/usr/bin/arm-none-eabi-"
}
TOOLS=${TOOLS:-arm-none-eabi-}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$here"

# r9 is the pointer into the BASIC program, and r10 the limit of the stack for
# the arithmetic, which programs use through the C library.
flags="-mcpu=arm2 -marm -mno-thumb-interwork -mfloat-abi=soft -O2 -std=gnu11
       -ffreestanding -fno-builtin -fno-strict-aliasing -fno-common
       -ffunction-sections -Wall -Wextra -Werror"
small="-Os -fno-move-loop-invariants -fno-tree-loop-optimize -fno-tree-sra -fno-shrink-wrap
       -frename-registers -fno-tree-sink -fno-caller-saves -fno-tree-dominator-opts"
objects= jobs=
# More options for one file
own() { sed -n "s/^$1 //p" flags.txt; }
for name in basicmod calls crt basic expr call tokens assembler fp kernel vducodes teletext config areas sprops path disc hard cache floppy newmap ramdisc \
            wimpmod wimp wimpwin wimpdraw wimpin wimpart \
            printer serial redirect keys more gs hooks desktopmod manager palette filer \
            soundmod sound voices librarymod library \
            real realfn fpemod fpe clibmod clibkern clibtext clibio clibfmt clibtime clibmath \
            fontmod font fontdraw \
            graphmod colour draw hourglass adfsmod discop created backup fscontrol fsmodule whole \
            commandmod utility podulemod podule country fscommand debugmod debug disasm spritemod sprite deskmod deskfs; do
    if [ -f "$name.S" ]; then
        ${TOOLS}as -mcpu=arm2 -o "$tmp/$name.o" "$name.S"
    elif [ "${name#clib}" != "$name" ]; then
        # The functions of the C library keep the condition flags and r10.
        # shellcheck disable=SC2086
        {
            case $name in clibmath) more= ;; *) more=$small ;; esac
            $CC $flags $more $(own "$name") -ffixed-r10 -fno-optimize-sibling-calls \
                -S -o "$tmp/$name.s" "$name.c"
            sed -e 's/^\tmov\(..\)\{0,1\}\tpc, lr/\tmovs\1\tpc, lr/' \
                -e 's/^\tldr\tpc, \[sp\], #4/\tldmfd\tsp!, {pc}^/' \
                -e 's/^\tpop\(.*\)\t\(.*pc}\)$/\tldmfd\1\tsp!, \2^/' "$tmp/$name.s" > "$tmp/$name.flags.s"
            ${TOOLS}as -mcpu=arm2 -o "$tmp/$name.o" "$tmp/$name.flags.s"
        } &
        jobs="$jobs $!"
    else
        case $name in fp|real) more=-ffixed-r10 ;; realfn) more="-ffixed-r10 $small" ;; basic|expr) more= ;; *) more=$small ;; esac
        # shellcheck disable=SC2086
        $CC $flags -ffixed-r9 $more $(own "$name") -c -o "$tmp/$name.o" "$name.c" &
        jobs="$jobs $!"
    fi
    objects="$objects $tmp/$name.o"
done
for job in $jobs; do wait "$job"; done
[ -z "${KEEP:-}" ] || ${TOOLS}size $objects > "$KEEP/sizes"
# shellcheck disable=SC2086
${TOOLS}ld -T link.ld --gc-sections --no-warn-mismatch -Map "$tmp/map" \
    -o "$tmp/image.elf" $objects
# The library again, linked elsewhere, for pack.c to check that it can move
# shellcheck disable=SC2086
${TOOLS}ld --defsym=ELSEWHERE=1 -T link.ld --gc-sections --no-warn-mismatch -o "$tmp/there.elf" $objects
${TOOLS}objcopy -O binary -j .library "$tmp/image.elf" "$tmp/library.bin"
${TOOLS}objcopy -O binary -j .library "$tmp/there.elf" "$tmp/library.there"
sh ../../econet/build.sh "$tmp"
for part in image low high gap1 gap2 gap3 gap4 gap5 gap7 gap8 gap9; do
    ${TOOLS}objcopy -O binary -j ".$part" "$tmp/image.elf" "$tmp/$part.bin"
done
# What is packed comes after the code, in the order of library.h
${HOSTCC:-cc} -O2 -std=c11 -Wall -Wextra -o "$tmp/pack" pack.c
set --
for name in library econet netfs netprint netstatus netfiler; do
    set -- "$@" "$tmp/$name.bin" "$tmp/$name.there"
done
"$tmp/pack" "$@" > "$tmp/packed"
cat "$tmp/packed" >> "$tmp/image.bin"
free=$((0x03870000 - 0x03820980 - $(wc -c < "$tmp/image.bin")))
echo "free after the C code: $free bytes" >&2
[ "$free" -ge 0 ]
[ -z "${KEEP:-}" ] || cp "$tmp/image.elf" "$tmp/image.bin" "$tmp"/[lhg]*.bin "$tmp/map" "$KEEP"
{
    echo '/* SPDX-License-Identifier: Apache-2.0'
    echo ' * Made by build.sh from the C sources here.  Do not edit. */'
    for part in image low high gap1 gap2 gap3 gap4 gap5 gap7 gap8 gap9; do
        echo "static const uint32_t c_$part[] = {"
        od -An -v -tx4 -w32 "$tmp/$part.bin" | sed 's/ \([0-9a-f]\{8\}\)/0x\1,/g'
        echo '};'
    done
} > "$tmp/image.inc"
mv "$tmp/image.inc" "$out"
