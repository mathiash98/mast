#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/dlls/run.sh [PART]: how DLLs are found, started and let go, in a 64-bit and a 32-bit program. MAST names another mast than
# build/mast.framework's.
set -euo pipefail
cd "$(dirname "$0")/../.."
here=$PWD/tests/dlls out=$PWD/build/tests/dlls
rm -rf "$out" && mkdir -p "$out"
mast=${MAST:-$PWD/build/mast.framework/Helpers/mast}
export MAST_CONTAINERS="$out/containers" MAST_TRANSLATIONS="$out/translations" MAST_CACHES="$out/caches" MAST_BUNDLES="$out/bundles" MAST_AUDIO=null MAST_LOGS=none MAST_CHOICES=none
failed=0
start() { (cd "$at" && perl -e 'alarm 60; exec @ARGV' "$mast" run "$@") 2>&1 | tr -d '\r' | grep -v "^mast: broken.dll needs missing.dll"; }
# said WHAT WANTED GOT
said() { [ "$2" = "$3" ] && echo "  $1: passed" || { failed=$((failed + 1)); printf '  %s: FAILED, wanted\n%s\n  got\n%s\n' "$1" "$2" "$3"; }; }
for bits in 64 32; do
  [ $bits = 64 ] && gcc=x86_64-w64-mingw32-gcc tool=x86_64-w64-mingw32-dlltool || gcc=i686-w64-mingw32-gcc tool=i686-w64-mingw32-dlltool
  at=$out/$bits; mkdir -p "$at/plug" "$at/lib"
  flags="-O1 -Wall -Wno-cast-function-type"
  # An import library for each, by its name and the function's.
  for one in far:far_f near:near_f base:base_up user:user_f missing:missing_f extra:far_f; do
    printf 'LIBRARY %s.dll\nEXPORTS\n %s\n' "${one%:*}" "${one#*:}" > "$at/lib/x.def"
    "$tool" -d "$at/lib/x.def" -l "$at/lib/lib${one%:*}.a"
  done
  $gcc $flags -shared "$here/far.c" -o "$at/far.dll"
  $gcc $flags -shared "$here/near.c" "$here/near.def" -o "$at/near.dll"
  sed 's/near/apart/g; s/far\./behind./' "$here/near.def" > "$at/lib/apart.def"
  $gcc $flags -shared "$here/near.c" "$at/lib/apart.def" -o "$at/plug/apart.dll"
  cp "$at/far.dll" "$at/plug/behind.dll"; cp "$at/far.dll" "$at/version.dll"; cp "$at/far.dll" "$at/winhttp.dll"
  $gcc $flags -shared "$here/base.c" -o "$at/base.dll"
  mkdir -p "$at/current/inner"; cp "$at/base.dll" "$at/current/inner"
  $gcc $flags -shared "$here/user.c" -o "$at/user.dll" -L"$at/lib" -lbase
  $gcc $flags -shared -DREFUSES "$here/user.c" -o "$at/refuses.dll" -L"$at/lib" -lbase
  $gcc $flags -shared "$here/broken.c" -o "$at/broken.dll" -L"$at/lib" -lfar -lmissing
  mkdir -p "$at/added"; cp "$at/far.dll" "$at/added/added.dll"; cp "$at/far.dll" "$at/current/here.dll"; cp "$at/far.dll" "$at/plug/extra.dll"
  $gcc $flags -shared -DWHOLE "$here/broken.c" -o "$at/plug/whole.dll" -L"$at/lib" -lextra
  $gcc $flags "$here/dlls.c" -o "$at/dlls.exe"
  $gcc $flags "$here/imports.c" -o "$at/imports.exe" -L"$at/lib" -lnear
  echo "$bits-bit"
  without="mast: whole.dll needs extra.dll, which is neither part of Mast nor beside the program"
  said "an import that leads on" "  imported: 1077
  freed: 1 1077" "$(start imports.exe)"
  said "a function that leads on" "forwarded: 5 checks, 0 failed" "$(start dlls.exe forwarded)"
  said "a load that fails" "  refuses starts, base 1
  refuses goes, base 1
  base goes
failing: 5 checks, 0 failed" "$(start dlls.exe failing)"
  said "a path from the program's folder" "  base goes
beside: 5 checks, 0 failed" "$(start dlls.exe beside)"
  said "the folders that a load names" "$without
flags: 19 checks, 0 failed" "$(start dlls.exe flags)"
  said "the folders that a program names" "$without
folders: 11 checks, 0 failed" "$(start dlls.exe folders)"
  said "a mod's DLL" "proxy: 4 checks, 0 failed" "$(MAST_GAME_OVERRIDE=version.dll=n,b start dlls.exe proxy)"
  said "a header that is gone" "wiped: $([ $bits = 64 ] && echo 3 || echo 2) checks, 0 failed" "$(start dlls.exe wiped)"
  said "the end of the process" "  user starts, base 1
ending: 1 checks, 0 failed
  user goes, base 1
  base goes" "$(start dlls.exe ending)"
done
[ $failed = 0 ] && echo "dlls: passed" || { echo "dlls: FAILED"; exit 1; }
