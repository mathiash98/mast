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
[ "$failed" = 0 ] && echo "all passed" || { echo "$failed FAILED"; exit 1; }
