#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Compiles the filing system module MemFS, the program FsTest, which uses it,
# PrTest, RdTest, SeTest, DiscTest, OsTest, PoTest, HfTest, NetTest and the modules CoreFS and MoreFS with the compiler of rom/c/compiler.sh.  The results are kept,
# so that the tests need no compiler.
#
#   sh scripts/camp/fs/build.sh [directory for them]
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
arm-none-eabi-as -mcpu=arm2 -o "$tmp/crt.o" "$root/rom/c/crt.S"
for name in MemFS FsTest PrTest RdTest SeTest DiscTest CoreFS MoreFS OsTest PoTest HfTest NetTest; do
    start=start at=0x8000 type=ff8 more=
    [ $name != MemFS ] || { start=module at=0 type=ffa more=-fpic; }
    [ $name != CoreFS ] || { start=core at=0 type=ffa more=-fpic; }
    [ $name != MoreFS ] || { start=more at=0 type=ffa more=-fpic; }
    arm-none-eabi-as -mcpu=arm2 -o "$tmp/$start.o" $start.S
    # shellcheck disable=SC2086
    "$gcc/bin/arm-none-eabi-gcc" -B/usr/bin/arm-none-eabi- -mcpu=arm2 -marm \
        -mno-thumb-interwork -mfloat-abi=soft -Os -std=gnu11 -ffreestanding -fno-builtin \
        -fno-strict-aliasing -Wall -Wextra -Werror $more -c -o "$tmp/$name.o" $name.c
    arm-none-eabi-ld -T link.ld --defsym=BASE=$at --no-warn-mismatch \
        -o "$tmp/$name.elf" "$tmp/$start.o" "$tmp/$name.o" "$tmp/crt.o"
    arm-none-eabi-objcopy -O binary "$tmp/$name.elf" "$out/$name,$type"
done
# What is in the ROMs of the expansion cards of the test: cards.py
for name in CardMod CardLdr; do
    type=ffa
    [ $name = CardMod ] || type=ffd
    arm-none-eabi-as -mcpu=arm2 -o "$tmp/$name.o" $name.S
    arm-none-eabi-ld -T link.ld --defsym=BASE=0 -o "$tmp/$name.elf" "$tmp/$name.o"
    arm-none-eabi-objcopy -O binary "$tmp/$name.elf" "$out/$name,$type"
done
