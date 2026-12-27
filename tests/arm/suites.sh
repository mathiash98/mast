#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/arm/suites.sh [SUITE...]: other suites of tests/ with their 64-bit programs made for ARM64 instead of x86-64. The suites
# call the compilers by name, so this puts others of the same names before them on PATH.
# KIND=arm64ec makes them ARM64EC programs instead, and SUITES names the suites too.
# ARM_TOOLS names the bin folder of an llvm-mingw. Without it nothing is tested. ARM_LIBS names a folder with more import
# libraries, for DLLs that llvm-mingw has none for.
set -uo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
tools=${ARM_TOOLS:-$root/build/lab/arm/llvm/bin}
libs=${ARM_LIBS:-$root/build/lab/arm/lib}
[ -x "$tools/aarch64-w64-mingw32-clang" ] || { echo "skipped: no compiler for ARM64 in $tools"; exit 0; }
kind=${KIND:-aarch64}
[ $# -gt 0 ] || set -- ${SUITES:-processes sockets printing framework services threads urls net gdiplus input media audio display ole winrt}
names=$(mktemp -d)
trap 'rm -rf "${names:?}"' EXIT
# ARM64EC programs have x86-64's CONTEXT, but not its instructions. tests/threads/run.sh leaves out the test of the cache of translated
# code by itself for both kinds, as none of theirs is translated.
theirs=$(printf 'tests/threads/%s.c ' breaks compat jumped meet moved order slots traps)
[ "$kind" = arm64ec ] || theirs+=$(printf 'tests/threads/%s.c ' before sorts tables top)
make() { # NAME TOOL ARGUMENTS...
  local name=$1 tool=$2; shift 2
  { echo '#!/bin/bash'
    # Programs of tests/threads that are about x86-64's own instructions or registers, and written with them.
    [ $name != gcc ] || printf 'a=(); for i in "$@"; do case " %s " in *" $i "*) i=%q ;; esac; a+=("$i"); done; set -- "${a[@]}"\n' "$theirs" "$names/none.c"
    printf 'exec %q' "$tools/$kind-w64-mingw32-$tool"; [ $# = 0 ] || printf ' %q' "$@"; echo ' "$@"'; } > "$names/x86_64-w64-mingw32-$name"
  chmod +x "$names/x86_64-w64-mingw32-$name"
}
common=(-Wno-everything -fms-extensions -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 "-L$libs")
echo '#include <stdio.h>
int main(void) { puts("only for x86-64"); return 0; }' > "$names/none.c"
make gcc clang "${common[@]}"
make g++ clang++ -std=gnu++20 "${common[@]}"
for tool in ar dlltool nm objcopy objdump strip windres; do make $tool $tool; done
export PATH="$names:$PATH"
failed=()
for suite in "$@"; do
  echo "== $suite, $kind"
  bash "tests/$suite/run.sh" || failed+=("$suite")
done
[ ${#failed[@]} = 0 ] && echo "$kind suites: passed" || { echo "$kind suites: FAILED: ${failed[*]}"; exit 1; }
