#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/intel/clock.sh: the clocks of the page that Windows shares with all programs, see clock.c. MAST is the package's command.
set -uo pipefail
cd "$(dirname "$0")/../.."
out=${OUT:-$PWD/build/tests/intel-clock}
rm -rf "${out:?}" && mkdir -p "$out"
export MAST_CONTAINERS="$out/containers" MAST_TRANSLATIONS="$out/translations" MAST_CACHES="$out/caches" MAST_LOGS=none
bad=0
for bits in 64 32; do
  [ $bits = 64 ] && kind=x86_64 || kind=i686
  $kind-w64-mingw32-gcc -O2 -Wall -Wno-format -static tests/intel/clock.c -o "$out/clock$bits.exe"
  "${MAST:-$PWD/build/intel/mast.framework/Helpers/mast}" run "$out/clock$bits.exe" || { echo "FAILED: the clocks in $bits bits"; bad=1; }
done
[ $bad = 0 ] && echo "clock: passed"
exit $bad
