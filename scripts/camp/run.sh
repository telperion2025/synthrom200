#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# run.sh - the synthrom200 boot camp: drive the ROM in Arculator the way a
# user would and report which known failings are still present.
#
# Run from the repository root:  sh scripts/camp/run.sh [test ...]
#   tests: matrix commands keys vdu disc robust programs   (default: all, ~30 minutes)
# Needs the same packages as scripts/arculator-test.sh; builds Arculator via
# that script the first time.  Results, screenshots and logs go to camp-out/;
# camp-out/report.md is the summary.  Exit status 1 if any check fails.
set -eu
root=$(pwd)
here=$root/scripts/camp
[ -f "$root/rom/mksynthrom.c" ] || { echo "run from the repository root" >&2; exit 2; }

make -s rom
if [ ! -x "$root/.arculator/arculator" ]; then
    sh "$root/scripts/arculator-test.sh"
fi
mkdir -p "$root/camp-out"

tests=${*:-matrix commands keys vdu disc robust programs}
for t in $tests; do
    echo "== $t"
    python3 "$here/$t.py" > "$root/camp-out/$t.out" 2>&1 || echo "   $t.py exited with an error; see camp-out/$t.out"
done
python3 "$here/report.py"
