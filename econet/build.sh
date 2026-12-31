#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Makes rom.inc, what is in the ROM of the card, from the sources here, with the
# compiler of rom/c/compiler.sh.  It is kept, so that the card can be built
# without that.
#
#   sh econet/build.sh [another place for it]
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$here/..
out=${1:-$here/rom.inc}
sh "$root/rom/c/compiler.sh"
gcc=$root/.armgcc/usr
export LD_LIBRARY_PATH="$gcc/lib/x86_64-linux-gnu"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$here"
arm-none-eabi-as -mcpu=arm2 -o "$tmp/crt.o" "$root/rom/c/crt.S"
make_one() {
    arm-none-eabi-as -mcpu=arm2 -o "$tmp/$1.S.o" "$1.S"
    objects=$tmp/$1.S.o
    if [ -f "$1.c" ]; then
        "$gcc/bin/arm-none-eabi-gcc" -B/usr/bin/arm-none-eabi- -mcpu=arm2 -marm \
            -mno-thumb-interwork -mfloat-abi=soft -Os -std=gnu11 -ffreestanding -fno-builtin \
            -fno-strict-aliasing -Wall -Wextra -Werror -fpic -I"$tmp" -c -o "$tmp/$1.c.o" "$1.c"
        # an address in constant data would be wrong where the module is
        if arm-none-eabi-objdump -r "$tmp/$1.c.o" | grep R_ARM_ABS32; then
            echo "$1.c: an address in constant data" >&2
            return 1
        fi
        objects="$objects $tmp/$1.c.o $tmp/crt.o"
    fi
    # shellcheck disable=SC2086
    arm-none-eabi-ld -T link.ld --defsym=BASE=0 --no-warn-mismatch -o "$tmp/$1.elf" $objects
    arm-none-eabi-objcopy -O binary "$tmp/$1.elf" "$tmp/$1.bin"
}
python3 art.py > "$tmp/icons.inc"
for name in loader econet netfs netprint netstatus netfiler; do make_one $name; done
python3 mkrom.py "$tmp" > "$tmp/rom.inc"
mv "$tmp/rom.inc" "$out"
