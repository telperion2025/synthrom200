#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Compiles the C code of the ROM for the ARM2 and writes it as image.inc,
# which mksynthrom.c includes, so that building the ROM needs no ARM compiler.
#
#   sh rom/c/build.sh [output]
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

# r9 is the pointer into the BASIC program.
flags="-mcpu=arm2 -marm -mno-thumb-interwork -mfloat-abi=soft -O2 -std=gnu11
       -ffreestanding -fno-builtin -fno-strict-aliasing -fno-common
       -ffunction-sections -Wall -Wextra -Werror"
objects= jobs=
for name in basicmod calls crt basic expr tokens assembler fp kernel path \
            wimpmod wimp wimpwin wimpdraw wimpin wimpart \
            desktopmod manager filer; do
    if [ -f "$name.S" ]; then
        ${TOOLS}as -mcpu=arm2 -o "$tmp/$name.o" "$name.S"
    else
        # shellcheck disable=SC2086
        $CC $flags -ffixed-r9 -c -o "$tmp/$name.o" "$name.c" &
        jobs="$jobs $!"
    fi
    objects="$objects $tmp/$name.o"
done
for job in $jobs; do wait "$job"; done
# shellcheck disable=SC2086
${TOOLS}ld -T link.ld --gc-sections --no-warn-mismatch -Map "$tmp/map" \
    -o "$tmp/image.elf" $objects
${TOOLS}objcopy -O binary -j .image "$tmp/image.elf" "$tmp/image.bin"
[ -z "${KEEP:-}" ] || cp "$tmp/image.elf" "$tmp/image.bin" "$tmp/map" "$KEEP"
{
    echo '/* SPDX-License-Identifier: Apache-2.0'
    echo ' * Made by build.sh from the C sources here.  Do not edit. */'
    od -An -v -tx4 -w32 "$tmp/image.bin" | sed 's/ \([0-9a-f]\{8\}\)/0x\1,/g'
} > "$tmp/image.inc"
mv "$tmp/image.inc" "$out"
