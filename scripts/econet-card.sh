#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Compiles the virtual Econet card, econet/card.c, as a podule of Arculator.
#
#   sh scripts/econet-card.sh <Arculator's folder>
#
# The folder is the one with podules/ in it.  The card's source needs
# podule_api.h from Arculator's source, which is looked for in src/ there, or
# in the folder that ARCULATOR_SRC names.  README.md in econet/ tells the rest.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
arc=${1:?"usage: sh scripts/econet-card.sh <folder of Arculator>"}
src=${ARCULATOR_SRC:-$arc/src}
[ -f "$src/podule_api.h" ] || { echo "$src/podule_api.h is not there: set ARCULATOR_SRC" >&2; exit 1; }
case $(uname -s) in
    Darwin) name=econet.dylib flags='-dynamiclib -undefined dynamic_lookup' ;;
    *) name=econet.so flags='-shared -fPIC' ;;
esac
mkdir -p "$arc/podules/econet"
# shellcheck disable=SC2086
${CC:-cc} -O2 -Wall -Wextra $flags -I"$src" -o "$arc/podules/econet/$name" "$root/econet/card.c"
echo "$arc/podules/econet/$name"
