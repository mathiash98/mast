#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# ios/build.sh [part...]: builds the runtime and the interpreter for iOS into build/ios, with no SDK of Apple's: libmast.a,
# runtime.a and libreaders.a, which an app links for the functions of ios/ios.h, and the folder of resources that they want. It
# takes what build.sh made of the tables, cpu/ and runtime/, so that one runs first. The parts are core, readers, host, resources and
# test, and without any it is all of them.
#
# LLVM is the folder of clang, lld and LLVM's tools, 18 or newer. DARWIN is one with the headers any-darwin-any and with
# libSystem.tbd, as Zig ships them in lib/libc/include and lib/libc/darwin. CORE names a library to take for runtime/ in
# place of what api-layer/build.sh wrote. BLOOD names Blood's compiler, as for readers/build.sh. The test runs on Linux, and
# wants aarch64-linux-gnu-gcc, x86_64-w64-mingw32-gcc and, where that isn't on arm64, qemu-aarch64.
set -euo pipefail
cd "$(dirname "$0")/.."
out=build/ios
mkdir -p "$out"
: "${LLVM:=/usr/lib/llvm-18/bin}" "${DARWIN:?the folder with any-darwin-any and libSystem.tbd}"
compile() { "$LLVM/clang" -target arm64-apple-ios17.4 -mcpu=apple-a12 -O2 "$@"; }
c() { compile -DMAST_IOS -Wall -Werror -Wno-nullability-completeness -Wno-deprecated-declarations -I ios/include -isystem "$DARWIN/any-darwin-any" -I . "$@"; }

# The last step of Rattle's writes LLVM's language for the Mac, build/NAME/arm64.ll, and the same makes iOS's object.
core() {
  cp build/cpu/arm64.ll "$out/cpu.ll"
  python3 ios/tools/order.py build/cpu/Functions "$out/cpu.ll"
  compile -Wno-override-module -c "$out/cpu.ll" -o "$out/cpu.o"
  local from=${CORE:-}
  if [ -z "$from" ]; then
    compile -Wno-override-module -c build/runtime/arm64.ll -o "$out/runtime.o"
    rm -f "$out/plain.a"
    "$LLVM/llvm-ar" --format=darwin rcs "$out/plain.a" "$out/runtime.o"
    from=$out/plain.a
  fi
  # The runtime names these itself, without host/tape.c between.
  "$LLVM/llvm-objcopy" --redefine-sym _mprotect=_mast_ios_mprotect --redefine-sym _mincore=_mast_ios_mincore "$from" "$out/runtime.a"
}
# The readers in Blood, as readers/build.sh makes them for the Mac. Its compiler wants a folder as Apple's SDK is, and /usr/bin/libtool.
readers() {
  local blood=${BLOOD:-$(bash tools/blood.sh)} here=$PWD sdk=$PWD/$out/sdk
  mkdir -p "$sdk/usr/lib" build/blood/home build/readers
  ln -sfn "$(cd "$DARWIN/any-darwin-any" && pwd)" "$sdk/usr/include"
  cp "$DARWIN/libSystem.tbd" "$sdk/usr/lib/"
  (cd readers && HOME=$here/build/blood/home BLOOD_IOS_SDK=$sdk "$blood" build readers --release --emit staticlib --target aarch64-apple-ios \
    --emit-header "$here/build/readers/readers.h" -o "$here/$out/libreaders.a")
}
host() {
  local part own=() mac=()
  for part in dispatch shims threads launch keychain narrow; do compile -DMAST_IOS -D__exit=_mast_ios_exit -I . -x assembler-with-cpp -c "host/$part.s" -o "$out/$part.o"; done
  compile -I . -x assembler-with-cpp -c build/thunks.s -o "$out/thunks.o"
  for part in tables text; do compile -c "build/$part.s" -o "$out/$part.o"; done
  # ios/ has its own of these, which are about memory.
  for part in jit_memory writable copy flush renew table ends; do mac+=("-D_x86_host_$part=_mast_mac_$part"); done
  compile "${mac[@]}" -x assembler-with-cpp -c cpu/host.s -o "$out/cpu-host.o"
  # The runtime asks the system through this file, and where iOS wants another way it asks ios/.
  for part in mmap mprotect msync; do own+=("-D$part=mast_ios_$part"); done
  c "${own[@]}" -D_exit=mast_ios_exit -Dposix_spawn=mast_ios_spawn -Dx86_host_clock_page=mast_mac_clock_page -c host/tape.c -o "$out/tape.o"
  for part in lock priority logs share readers; do c -c "host/$part.c" -o "$out/$part.o"; done
  for part in memory entry jit stubs; do c -c "ios/$part.c" -o "$out/ios-$part.o"; done
  rm -f "$out/libmast.a"
  "$LLVM/llvm-ar" --format=darwin rcs "$out/libmast.a" "$out"/{dispatch,shims,threads,launch,keychain,narrow,thunks,tables,text,cpu-host,tape,lock,priority,logs,share,readers,ios-memory,ios-entry,ios-jit,ios-stubs,cpu}.o
}
resources() {
  rm -rf "$out/resources"
  mkdir -p "$out/resources"
  python3 tools/hive.py resources/registry.txt build/resources/system.hive
  python3 tools/hive.py resources/zones.txt build/resources/zones.hive
  cp -R build/resources/system build/resources/{system.hive,zones.hive,signatures.db} "$out/resources/"
  cp -R resources/files/. "$out/resources/system/"
  # Tools that sign an app leave its empty folders out, so ios/entry.c makes them again from this list.
  grep -v '^#' resources/folders > "$out/resources/folders"
}

# A library in name alone, with those of Apple's functions that the program needs.
stub() { # stub NAME PATH FUNCTIONS
  mkdir -p "$out/stubs"
  { printf -- "--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-ios ]\ninstall-name: '%s'\nexports:\n  - targets: [ arm64-ios ]\n" "$2"
    printf "    symbols: [ %s ]\n...\n" "$(printf "'%s'\n" $3 | paste -sd, -)"; } > "$out/stubs/$1.tbd"
}
link() { # link PROGRAM MAIN.o
  local parts=("$2" "$out/libmast.a" "$out/runtime.a" "$out/libreaders.a") f=System/Library/Frameworks
  # llvm-nm fails for a member that is no object, as a library of Rust's has one; what is missing the linker tells.
  { "$LLVM/llvm-nm" -u "${parts[@]}" 2> /dev/null || true; } | awk '{print $NF}' | grep '^_' | sort -u > "$out/undefined"
  { "$LLVM/llvm-nm" -gU "${parts[@]}" 2> /dev/null || true; } | awk 'NF == 3 {print $3}' | sort -u > "$out/defined"
  tr -s " ,[]'" '\n' < "$DARWIN/libSystem.tbd" | sort -u > "$out/apple"
  comm -23 "$out/undefined" "$out/defined" > "$out/needed"
  comm -23 "$out/needed" "$out/apple" > "$out/other"
  stub libSystem /usr/lib/libSystem.B.dylib "$(comm -12 "$out/needed" "$out/apple") dyld_stub_binder"
  stub libcompression /usr/lib/libcompression.dylib "$(grep '^_compression_' "$out/other")"
  stub CoreFoundation "/$f/CoreFoundation.framework/CoreFoundation" "$(grep -E '^_k?CF' "$out/other")"
  stub Security "/$f/Security.framework/Security" "$(grep -E '^_k?Sec' "$out/other")"
  "$LLVM/ld64.lld" -arch arm64 -platform_version ios 17.4 26.0 -adhoc_codesign -dead_strip -no_fixup_chains -o "$1" \
    "${parts[@]}" "$out"/stubs/{libSystem,libcompression,CoreFoundation,Security}.tbd
}
# ios/test/run.c says what this is: the program for iOS, on Linux, first interpreted and then translated.
test() {
  local how run=() container
  c -c ios/test/main.c -o "$out/test-main.o"
  link "$out/mast-test" "$out/test-main.o"
  aarch64-linux-gnu-gcc -O1 -w -rdynamic ios/test/run.c -o "$out/run" -Wl,--no-as-needed -lm -ldl
  x86_64-w64-mingw32-gcc -O1 -s tests/exit/hello.c -o "$out/hello.exe"
  [ "$(uname -sm)" = "Linux aarch64" ] || run=(qemu-aarch64 -L /usr/aarch64-linux-gnu)
  for how in interpreted translated; do
    container=$(mktemp -d)
    env $([ $how = interpreted ] || echo RUN_DEBUGGER=there) "${run[@]}" "$out/run" "$out/mast-test" "$container" "$out/resources" "$out/hello.exe" > "$out/$how.txt" && code=0 || code=$?
    rm -rf "$container"
    printf 'Hello from Windows, with 0 arguments.\r\n' | cmp - "$out/$how.txt" && [ $code = 42 ] || { echo "error: $how, exit code $code" >&2; return 1; }
    echo "$how: ok"
  done
}

[ $# -gt 0 ] || set -- core readers host resources test
for part; do printf '\n== %s\n' "$part"; "$part"; done
