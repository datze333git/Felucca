#!/bin/sh
# SPDX-License-Identifier: MIT
# Release-candidate checks that need the target toolchain, done in a COPY of the tree so that nothing in this
# tree's build/ (packages, build/felucca.dis, build/felucca.fwsc) is read, changed or overwritten:
#   1. build the FELUCCA image in the copy (no EASAL_BUILD), then run tests/target_budget.py on ITS disassembly
#      (this is the "target-budget tests build the correct Felucca target" fix)
#   2. build the EASEL image in the copy (EASAL_BUILD=1 --release $EASEL_REL) and check its identity
#   3. print the SHA-256 of both images
# Nothing is flashed and no package leaves the copy. The copy is $RC_WORK (default /tmp/rc_work) and is kept
# for inspection; it is replaced on the next run.
#   sh tests/run_rc.sh              both builds
#   EASEL_REL=1.0.0-check sh tests/run_rc.sh
set -eu
cd "$(dirname "$0")/.."
SRC="$(pwd)"
WORK="${RC_WORK:-/tmp/rc_work}"
REL="${EASEL_REL:-1.0.0-check}"
case "$WORK" in /tmp/*|/private/tmp/*|/var/folders/*) ;; *) echo "RC_WORK must be below /tmp"; exit 1;; esac

rm -rf "$WORK"
mkdir -p "$WORK"
# the sources only: no build/, no .git; the submodule contents (firmware/bsp, firmware/engines) are plain files here
rsync -a --exclude build --exclude .git --exclude __pycache__ ./ "$WORK/"
cd "$WORK"
fail=0

echo "== 1. Felucca image (copy: $WORK)"
env -u EASAL_BUILD ./build.sh > "$WORK/felucca_build.log" 2>&1 || { echo "FAIL: Felucca build"; tail -20 "$WORK/felucca_build.log"; exit 1; }
tail -4 "$WORK/felucca_build.log"
grep -q '^analog_render:' build/felucca.dis || { echo "FAIL: the copy's felucca.dis is not a Felucca image"; exit 1; }
grep -q 'identity FM-1_9' "$WORK/felucca_build.log" || grep -q 'identity FM-1_900' "$WORK/felucca_build.log" || { echo "FAIL: Felucca identity"; fail=1; }
python3 tests/target_budget.py build/felucca.dis tests/target_budget.txt || fail=1
FEL_SHA="$(shasum -a 256 build/felucca.bin | cut -d' ' -f1)"
echo "Felucca app image SHA-256 $FEL_SHA"

echo "== 2. Easel image $REL (copy)"
EASAL_BUILD=1 ./build.sh --release "$REL" > "$WORK/easel_build.log" 2>&1 || { echo "FAIL: Easel build"; tail -20 "$WORK/easel_build.log"; exit 1; }
grep -E 'ok|FAIL|package|identity' "$WORK/easel_build.log" | tail -12
grep -q 'identity FM-1_EASAL' "$WORK/easel_build.log" || { echo "FAIL: Easel identity is not FM-1_EASAL"; fail=1; }
grep -q 'FAIL' "$WORK/easel_build.log" && { echo "FAIL: build checks"; fail=1; }
EAS_SHA="$(shasum -a 256 "build/easel-$REL.fwsc" | cut -d' ' -f1)"
echo "Easel package (copy) easel-$REL.fwsc SHA-256 $EAS_SHA"
echo "Easel .fwsc and images stay in $WORK/build only."

[ "$fail" -eq 0 ] && { echo "RC CHECKS PASSED"; exit 0; }
echo "RC CHECKS FAILED"
exit 1
