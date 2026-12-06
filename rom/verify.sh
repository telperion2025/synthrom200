#!/bin/sh
# Verify that the generated ROM matches the recorded baseline byte-for-byte.
# This catches accidental branch/fixup changes in the generator.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root"

if [ ! -f roms/synthrom200 ]; then
    echo "rom/verify.sh: roms/synthrom200 is missing; run 'make rom'" >&2
    exit 1
fi

if command -v sha256sum >/dev/null 2>&1; then
    exec sha256sum -c rom/synthrom200.sha256
elif command -v shasum >/dev/null 2>&1; then
    exec shasum -a 256 -c rom/synthrom200.sha256
else
    echo "rom/verify.sh: need sha256sum or shasum" >&2
    exit 1
fi
