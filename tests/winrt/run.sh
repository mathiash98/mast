#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/winrt/run.sh [PROGRAM...]: the Windows Runtime's classes that Mast has: the programs beside it, or those named, each for
# x86-64 and for 32-bit.
# `host/build.sh` comes first; MAST is the package's command, if it is another one. The controllers are a file, and nothing of the
# user's is read or changed. tests/arm/suites.sh runs it with programs for ARM64.
set -euo pipefail
cd "$(dirname "$0")/../.."
here=$PWD/tests/winrt out=$PWD/build/tests/winrt
mast=${MAST:-$PWD/build/mast.framework/Helpers/mast}
rm -rf "$out" && mkdir -p "$out"
export MAST_CONTAINERS="$out/containers" MAST_TRANSLATIONS="$out/translations" MAST_CACHES="$out/caches" MAST_AUDIO=null MAST_LOGS=none MAST_PADS="$out/pads"
cd "$out"        # the programs write the controllers' file where they are started
failed=0
[ $# != 0 ] || set -- $(cd "$here" && ls *.cpp | sed 's/\.cpp$//')
for name in "$@"; do
for width in x86_64 i686; do
  [ $width = i686 ] || [ $name != narrow ] || continue
  $width-w64-mingw32-g++ -std=gnu++20 -O2 -Wall -Wno-missing-field-initializers -static "$here/$name.cpp" -o "$out/$name.exe" -lruntimeobject -liphlpapi -lole32 -luuid
  echo "$name, $width"
  rm -f "$out/pads" "$out/pads.motors"
  rm -f "$out/toasts"
  [ $name != toast ] || { printf '%s\n' "until $out/toasts ^64 notice" "wait 300" "notice 64" > "$out/script"; export MAST_TRAY_LOG="$out/toasts" MAST_INPUT_SCRIPT="$out/script"; }
  timeout 120 "$mast" run "$out/$name.exe" > "$out/$name.txt" 2>&1 || true
  if [ $name = toast ]; then
    unset MAST_TRAY_LOG MAST_INPUT_SCRIPT
    shown="64 notice [Title] The second line ö|64 notice [Title] The second line ö|64 notice silent [] |64 notice [Title] The second line ö|64 notice silent [] |64 notice silent [] Alone|64 notice silent [] |"
    [ "$(tr '\n' '|' < "$out/toasts")" = "$shown" ] || { echo "the Mac would have shown: $(cat "$out/toasts")" >> "$out/$name.txt"; sed -i '' 's/done, 0 failed/done, but not shown so/' "$out/$name.txt"; }
  fi
  cat "$out/$name.txt"
  want=$(sed -n 's/^static const Test tests\[\] = //p' "$here/$name.cpp" | grep -o '{ "' | wc -l | tr -d ' ')
  if [ "$(grep -c ': done, 0 failed' "$out/$name.txt")" = "$want" ]; then echo "  ok"; else echo "  FAILED"; failed=$((failed + 1)); fi
done
done
[ "$failed" = 0 ] && echo "winrt: passed" || { echo "winrt: $failed failed"; exit 1; }
