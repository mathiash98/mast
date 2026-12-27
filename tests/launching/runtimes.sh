#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/launching/runtimes.sh INSTALLER DLL [NAME]: a game that needs the function NAME of DLL, one that Mast lacks, with Microsoft's INSTALLER in the folder beside it. Mast installs it for every program without a
# window, and the game starts. The installer is Microsoft's and isn't part of Mast, so no suite runs this. MAST_FRAMEWORK as in run.sh.
set -uo pipefail
cd "$(dirname "$0")/../.."
[ $# -ge 2 ] || { echo "runtimes.sh INSTALLER DLL"; exit 2; }
out=$(mktemp -d); trap 'rm -rf "${out:?}"' EXIT
export MAST_CONTAINERS="$out/containers" MAST_BUNDLES="$out/apps" MAST_AGENTS="$out/agents" MAST_TRANSLATIONS="$out/translations" MAST_CACHES="$out/caches"
export MAST_AUDIO=null MAST_LOGS=none MAST_CHOICES=none MAST_APP_LOG="$out/app.log" MAST_NO_TRASH=1 MAST_TRASH="$out/Trash" MAST_BUNDLES_LOG="$out/bundles.log"
framework=${MAST_FRAMEWORK:-$PWD/build/mast.framework} app=${MAST_APP:-$(dirname "${MAST_FRAMEWORK:-$PWD/build/mast.framework}")/Mast.app}/Contents/MacOS/Mast
game=$out/Game/Binaries/game.exe; mkdir -p "$out/Game/Binaries" "$out/Game/_Redist"
cp "$1" "$out/Game/_Redist/" || exit 1
# The C runtime's memcpy, which each of them has.
printf 'LIBRARY %s\nEXPORTS\n%s\n' "$2" "${3:-memcpy}" > "$out/one.def"
x86_64-w64-mingw32-dlltool -d "$out/one.def" -l "$out/one.a"
printf '__declspec(dllimport) void %s(void);\nvoid *volatile used = (void *)%s;\nint start(void) { return 0; }\n' "${3:-memcpy}" "${3:-memcpy}" > "$out/one.c"
x86_64-w64-mingw32-gcc -w -fno-builtin -nostdlib -mwindows -e start "$out/one.c" "$out/one.a" -o "$game" || exit 1
began=$(date +%s)
MAST_ADDON_ANSWER=install MAST_APP_OPEN="$game" perl -e 'alarm 600; exec { $ARGV[0] } @ARGV' "$app"
cat "$MAST_APP_LOG"; echo "$(($(date +%s) - began)) s"; cat "$MAST_CONTAINERS/shared/.mast.addons"
grep -q "^addon " "$MAST_APP_LOG" && grep -q "^ended 0 $game" "$MAST_APP_LOG" && echo "runtimes: passed" || { echo "runtimes: FAILED"; exit 1; }
