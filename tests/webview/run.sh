#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/webview/run.sh: the web browser control in a program's window, at 64 and 32 bits, with the network and without. The windows stay
# hidden, and no page is from the network. MAST names another mast.
set -uo pipefail
cd "$(dirname "$0")/../.."
out=$PWD/build/tests/webview
mast=${MAST:-$PWD/build/mast.framework/Helpers/mast}
rm -rf "$out" && mkdir -p "$out"
export MAST_CONTAINERS="$out/containers" MAST_TRANSLATIONS="$out/translations" MAST_LOGS=none MAST_CHOICES=none MAST_BUNDLES=none
failed=0
for c in x86_64 i686; do
  $c-w64-mingw32-gcc -O1 -Wall -static tests/webview/control.c -o "$out/control-$c.exe" -lole32 -loleaut32 -luuid || exit 1
  for network in on off; do
    echo "$c, network $network:"
    (cd "$out" && MAST_NETWORK=$network perl -e 'alarm 180; exec @ARGV' "$mast" run "control-$c.exe") || failed=$((failed + 1))
  done
done
# Where the page is: its own place, and what of it can be seen, in the program's window.
expected="page 48 138 696 344 seen 48 138 672 275
page 24 69 696 344 seen 24 69 696 344
page 14 69 710 600 seen 24 69 696 344
page 14 69 710 600 seen 24 69 300 200
page not seen"
for c in x86_64 i686; do
  $c-w64-mingw32-gcc -O1 -Wall -static tests/webview/frame.c -o "$out/frame-$c.exe" -lole32 -loleaut32 -luuid || exit 1
  log=$out/places-$c
  (cd "$out" && MAST_WEB_LOG=$log perl -e 'alarm 60; exec @ARGV' "$mast" run "frame-$c.exe") || { echo "frame, $c: FAILED"; failed=$((failed + 1)); }
  got=$(uniq "$log")
  [ "$got" = "$expected" ] && echo "frame, $c: passed" || { echo "frame, $c: FAILED"; diff <(echo "$expected") <(echo "$got"); failed=$((failed + 1)); }
done
[ "$failed" = 0 ] && echo "all passed" || { echo "$failed FAILED"; exit 1; }
