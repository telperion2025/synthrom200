#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Compiles the network modules for the ROM: rom/c/build.sh calls it and packs
# what it makes.
#
#   sh econet/build.sh <directory>
#
# The directory has image.elf, with the functions of the ROM.  Each module is
# linked twice, as <name>.bin and <name>.there, so that pack.c can check that it
# can be anywhere.
set -eu
tmp=$1
cd "$(dirname -- "$0")"
root=..
gcc=$root/.armgcc/usr
export LD_LIBRARY_PATH="$gcc/lib/x86_64-linux-gnu"
python3 art.py > "$tmp/icons.inc"
arm-none-eabi-as -mcpu=arm2 -o "$tmp/rom.o" rom.S
rom=$(arm-none-eabi-nm "$tmp/rom.o" | sed -n 's/^ *U rom_//p' | while read -r name; do
    arm-none-eabi-nm "$tmp/image.elf" | sed -n "s/^\([0-9a-f]*\) T $name\$/--defsym=rom_$name=0x\1/p"
done)
make_one() {
    arm-none-eabi-as -mcpu=arm2 -o "$tmp/$1.S.o" "$1.S"
    objects=$tmp/$1.S.o
    if [ -f "$1.c" ]; then
        # shellcheck disable=SC2086
        "$gcc/bin/arm-none-eabi-gcc" -B/usr/bin/arm-none-eabi- -mcpu=arm2 -marm \
            -mno-thumb-interwork -mfloat-abi=soft -Os -std=gnu11 -ffreestanding -fno-builtin \
            -fno-strict-aliasing -Wall -Wextra -Werror -fpic ${NET_FLAGS:-} -I"$tmp" -c -o "$tmp/$1.c.o" "$1.c"
        # an address in constant data would be wrong where the module is
        if arm-none-eabi-objdump -r "$tmp/$1.c.o" | grep R_ARM_ABS32; then
            echo "$1.c: an address in constant data" >&2
            return 1
        fi
        objects="$objects $tmp/$1.c.o $tmp/rom.o"
    fi
    for place in bin:0x03900000 there:0x03A00000; do
        # shellcheck disable=SC2086
        arm-none-eabi-ld -T link.ld --gc-sections --defsym=BASE=${place#*:} $rom --no-warn-mismatch \
            -o "$tmp/$1.elf" $objects
        arm-none-eabi-objcopy -O binary "$tmp/$1.elf" "$tmp/$1.${place%:*}"
    done
}
for name in econet netfs netprint netstatus netfiler; do make_one $name; done
