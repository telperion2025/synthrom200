#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Compiles the C programs that test the Shared C Library, with the compiler of
# rom/c/compiler.sh.  The results are kept, so that the tests need no compiler.
#
#   sh scripts/camp/clib/build.sh [directory for the programs]
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$here/../../..
sh "$root/rom/c/compiler.sh"
gcc=$root/.armgcc/usr
export LD_LIBRARY_PATH="$gcc/lib/x86_64-linux-gnu"
out=$(CDPATH= cd -- "${1:-$here/bin}" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$here"
for name in crt stubs module; do
    arm-none-eabi-as -mcpu=arm2 -o "$tmp/$name.o" $name.S
done
for source in C*.c; do
    name=${source%.c} start=crt at=0x8000 type=ff8 more=
    [ "$name" != CModule ] || { start=module at=0 type=ffa more=-fpic; }
    # shellcheck disable=SC2086
    "$gcc/bin/arm-none-eabi-gcc" -B/usr/bin/arm-none-eabi- -mcpu=arm2 -marm \
        -mno-thumb-interwork -mfloat-abi=soft -O1 -std=gnu11 -ffreestanding -fno-builtin \
        -ffixed-r10 -fno-strict-aliasing -Wall -Wextra -Werror $more \
        -c -o "$tmp/$name.o" "$source"
    arm-none-eabi-ld -T link.ld --defsym=BASE=$at --no-warn-mismatch \
        -o "$tmp/$name.elf" "$tmp/$start.o" "$tmp/stubs.o" "$tmp/$name.o"
    arm-none-eabi-objcopy -O binary "$tmp/$name.elf" "$out/$name,$type"
done
