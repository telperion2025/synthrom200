#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Gets the compiler for build.sh into .armgcc/: gcc 6.3.1, one of the last
# that makes code for the ARM2, from the Ubuntu 18.04 archive.  Nothing is
# installed.  Needs curl, dpkg-deb and the packages binutils-arm-none-eabi,
# libmpc3 and libmpfr6.  Only for changing the C code: the ROM itself is built
# from image.inc.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
dir=$root/.armgcc
[ ! -x "$dir/usr/bin/arm-none-eabi-gcc" ] || exit 0
mkdir -p "$dir"
get() {
    curl -fsSL --retry 3 -o "$dir/package.deb" "http://archive.ubuntu.com/ubuntu/pool/$1"
    echo "$2  $dir/package.deb" | sha256sum -c -
    dpkg-deb -x "$dir/package.deb" "$dir"
    rm "$dir/package.deb"
}
get main/i/isl/libisl15_0.16.1-1_amd64.deb 842d832c28ded8725303ef42e81ff3b190371ab1f0617196a5290adf91e3a60d
get universe/g/gcc-arm-none-eabi/gcc-arm-none-eabi_6.3.1+svn253039-1build1_amd64.deb ff0af32a53aa8023eb7a5df6e7b2dfa8b24ea6e338a669dfbdeb92ffade3c15f
