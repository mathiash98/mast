#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# ios/build.sh [part...]: builds the runtime and the interpreter for iOS into build/ios, with no SDK of Apple's: libmast.a,
# runtime.a and libreaders.a, which an app links for the functions of ios/ios.h, and the folder of resources that they want. It
# takes what build.sh made of the tables, cpu/ and runtime/, so that one runs first. Frameworks has Mast seven times more, for the
# programs that others start, see ios/shared.h: an app has as many of these as it wants programs beside the first one. A bridge's
# library is there too, once for each program that uses it at a time, see ios/bridges.c, and its bridge.conf is among the resources.
# The parts are core, readers, host, resources, copies and test, and without any it is all of them. And there are mullion, and
# Mast's own bridges, which are input for controllers, audio, net and media, and app, an app of all of it: see docs/ios.md.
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
  local from=${CORE:-} part
  if [ -z "$from" ]; then
    compile -Wno-override-module -c build/runtime/arm64.ll -o "$out/runtime.o"
    rm -f "$out/plain.a"
    "$LLVM/llvm-ar" --format=darwin rcs "$out/plain.a" "$out/runtime.o"
    from=$out/plain.a
  fi
  # The runtime names these itself, without host/tape.c between.
  local own=() list=posix_spawn_file_actions
  for part in mprotect mincore signal; do own+=(--redefine-sym "_$part=_mast_ios_$part"); done
  for part in getaddrinfo getnameinfo; do own+=(--redefine-sym "_$part=_mast_ios_$part"); done
  own+=(--redefine-sym _mast_thread_level=_mast_ios_thread_level)
  for part in init destroy adddup2; do own+=(--redefine-sym "_${list}_$part=_mast_ios_actions_$part"); done
  for part in addopen addinherit_np; do own+=(--redefine-sym "_${list}_$part=_mast_ios_actions_other"); done
  "$LLVM/llvm-objcopy" "${own[@]}" "$from" "$out/runtime.a"
  python3 ios/tools/state.py "$out/runtime.a"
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
  local part own=() mac=() held=() asks=()
  # What a program gets from the system is given back at its end, see ios/held.c, and its threads are stopped. Its environment is its own.
  for part in open openat fcntl ioctl mmap munmap getenv; do held+=("-D_$part=_mast_ios_$part"); done
  held+=(-D_pthread_create=_mast_ios_thread -D__exit=_mast_ios_exit)
  for part in dispatch shims threads launch keychain narrow native; do compile -DMAST_IOS "${held[@]}" -I . -x assembler-with-cpp -c "host/$part.s" -o "$out/$part.o"; done
  compile -I . -x assembler-with-cpp -c build/thunks.s -o "$out/thunks.o"
  for part in tables text; do compile -c "build/$part.s" -o "$out/$part.o"; done
  # ios/ has its own of these, which are about memory.
  for part in jit_memory writable copy flush renew table ends; do mac+=("-D_x86_host_$part=_mast_mac_$part"); done
  compile "${held[@]}" "${mac[@]}" -x assembler-with-cpp -c cpu/host.s -o "$out/cpu-host.o"
  # The runtime asks the system through this file, and where iOS wants another way it asks ios/.
  for part in mmap mprotect msync; do own+=("-D$part=mast_ios_$part"); done
  c "${own[@]}" -include ios/tape.h -Dpthread_create=mast_ios_thread -D_exit=mast_ios_exit -Dx86_host_clock_page=mast_mac_clock_page -c host/tape.c -o "$out/tape.o"
  for part in lock priority logs; do c -c "host/$part.c" -o "$out/$part.o"; done
  c -Dmast_share_word=mast_mac_share_word -c host/share.c -o "$out/share.o"
  c -Dcalloc=mast_ios_calloc -Dfree=mast_ios_free -c host/readers.c -o "$out/readers.o"
  # Bridges: what these call of native code's and of the runtime's goes by ios/bridges.c, and their state is the program's too.
  for part in native_invoke bridge_ask; do asks+=("-Dmast_$part=mast_ios_$part"); done
  for part in lock unlock; do asks+=("-Dmast_runtime_$part=mast_ios_bridge_$part"); done
  for part in dlopen dlerror getenv open close mkstemp; do asks+=("-D$part=mast_ios_$part"); done
  for part in bridge bridge-structures bridge-narrow; do c "${asks[@]}" -fblocks -fno-zero-initialized-in-bss -c "host/$part.c" -o "$out/$part.o"; done
  python3 ios/tools/state.py "$out"/{cpu-host,threads,bridge,bridge-narrow}.o
  # Drawing is the Mac's. The headers of Apple's for it are ios/include's, which have the types that it uses in fewer kinds than Apple's.
  c -Dmast_gdi=mast_mac_gdi -Dopen=mast_ios_open -Dmkstemp=mast_ios_mkstemp -fblocks -Wno-incompatible-pointer-types -Wno-four-char-constants -Wno-multichar -c host/draw.c -o "$out/draw.o"
  # iOS doesn't tell which roots it trusts, so mast_trusted is one of ios/stubs.c's.
  c -Dmast_trusted=mast_mac_trusted -fblocks -c host/secure.c -o "$out/secure.o"
  for part in memory entry jit stubs held threads processes broker sockets bridges faces desktop layers drawing; do c -fblocks -c "ios/$part.c" -o "$out/ios-$part.o"; done
  rm -f "$out/libmast.a"
  "$LLVM/llvm-ar" --format=darwin rcs "$out/libmast.a" "$out"/{dispatch,shims,threads,launch,keychain,narrow,native,thunks,tables,text,cpu-host,tape,lock,priority,logs,share,readers,bridge,bridge-structures,bridge-narrow,ios-memory,ios-entry,ios-jit,ios-stubs,ios-held,ios-threads,ios-processes,ios-broker,ios-sockets,ios-bridges,ios-faces,ios-desktop,ios-layers,ios-drawing,draw,secure,cpu}.o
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
link() { # link TO [OBJECT OR OPTION OF THE LINKER]...
  local to=$1 parts=("$out/libmast.a" "$out/runtime.a" "$out/libreaders.a") own=() f=System/Library/Frameworks part
  shift
  for part; do case $part in *.o) own+=("$part");; esac; done
  # llvm-nm fails for a member that is no object, as a library of Rust's has one; what is missing the linker tells.
  { "$LLVM/llvm-nm" -u "${own[@]}" "${parts[@]}" 2> /dev/null || true; } | awk '{print $NF}' | grep '^_' | sort -u > "$out/undefined"
  { "$LLVM/llvm-nm" -gU "${own[@]}" "${parts[@]}" 2> /dev/null || true; } | awk 'NF == 3 {print $3}' | sort -u > "$out/defined"
  tr -s " ,[]'" '\n' < "$DARWIN/libSystem.tbd" | sort -u > "$out/apple"
  comm -23 "$out/undefined" "$out/defined" > "$out/needed"
  comm -23 "$out/needed" "$out/apple" > "$out/other"
  stub libSystem /usr/lib/libSystem.B.dylib "$(comm -12 "$out/needed" "$out/apple") dyld_stub_binder"
  stub libcompression /usr/lib/libcompression.dylib "$(grep '^_compression_' "$out/other")"
  stub CoreFoundation "/$f/CoreFoundation.framework/CoreFoundation" "$(grep -E '^_k?CF|^___CFC' "$out/other")"
  stub Security "/$f/Security.framework/Security" "$(grep -E '^_k?Sec' "$out/other")"
  stub CoreText "/$f/CoreText.framework/CoreText" "$(grep -E '^_k?CT' "$out/other")"
  stub CoreGraphics "/$f/CoreGraphics.framework/CoreGraphics" "$(grep -E '^_k?CG' "$out/other" | grep -v '^_CGImageSource')"
  stub ImageIO "/$f/ImageIO.framework/ImageIO" "$(grep '^_CGImageSource' "$out/other")"
  "$LLVM/ld64.lld" -arch arm64 -platform_version ios 17.4 26.0 -adhoc_codesign -dead_strip -no_fixup_chains -o "$to" \
    "$@" "${parts[@]}" "$out"/stubs/{libSystem,libcompression,CoreFoundation,CoreGraphics,CoreText,ImageIO,Security}.tbd
}
# As many as MAST_COPIES of ios/shared.h says, less the app's own.
copies() {
  local n
  mkdir -p "$out/Frameworks"
  for n in {1..7}; do link "$out/Frameworks/libmast-copy$n.dylib" -dylib -install_name "@rpath/libmast-copy$n.dylib" -exported_symbol _mast_ios_join; done
}
# What the library LOG/first asks of Apple, which is linked with nothing: `with` gets the libraries and frameworks that have it, and `any`
# what more than one could have. In no other is anything looked for.
apples() { # apples LOG
  local log=$1 f=System/Library/Frameworks part how names
  with=("$out/stubs/libSystem.tbd") any=()
  "$LLVM/llvm-nm" -u "$log/first" | awk '{print $NF}' | sort -u > "$log/all"
  tr -s " ,[]'" '\n' < "$DARWIN/libSystem.tbd" | sort -u > "$out/apple"
  comm -23 "$log/all" "$out/apple" > "$log/other"
  # Which of Foundation and CoreFoundation has a class differs between systems: dyld looks in both.
  { grep -E '^_NS|^___NS|^_OBJC_CLASS_\$_(NS[^O]|CA)' "$log/other" || true; } | grep -vx _NSLog > "$log/any" || true
  while read -r part; do any+=(-U "$part"); done < "$log/any"
  { comm -23 "$log/other" "$log/any"; [ ! -s "$log/any" ] || echo _NSLog; } | sort -u > "$log/left"
  stub libSystem /usr/lib/libSystem.B.dylib "$(comm -12 "$log/all" "$out/apple") dyld_stub_binder"
  # The first line whose expression fits a name says where it is. What an older system has not is weak.
  while read -r part how names; do
    grep -E "$names" "$log/left" > "$log/here" || continue
    grep -vE "$names" "$log/left" > "$log/rest" || true
    mv "$log/rest" "$log/left"
    case $part in lib*) stub "$part" "/usr/lib/$part.dylib" "$(cat "$log/here")";; *) stub "$part" "/$f/$part.framework/$part" "$(cat "$log/here")";; esac
    [ "$how" = weak ] && with+=(-weak_library)
    with+=("$out/stubs/$part.tbd")
  done << 'END'
libobjc.A strong ^_objc_|^___?objc_|^_class_|^_method_|^_object_|^_sel_|^_OBJC_(META)?CLASS_\$_NSObject$|^_OBJC_EHTYPE
libsqlite3 strong ^_sqlite3_
libcompression strong ^_compression_
libz.1 strong ^_(inflate|deflate|compress|uncompress|crc32|adler32|zlib)
Foundation strong ^_NSLog$
CFNetwork strong ^_k?CF(Network|Proxy)
CoreFoundation strong ^_k?CF|^___CFC
CoreText strong ^_k?CT
ImageIO strong ^_CGImageSource
CoreGraphics strong ^_k?CG
QuartzCore strong ^_CACurrentMediaTime$
MetalFX weak ^_(OBJC_CLASS_._)?MTLFX
Metal weak ^_(OBJC_CLASS_._)?MTL
AudioToolbox strong ^_(Audio|ExtAudio|MusicDevice)
AVFAudio strong ^_AVAudio
CoreMIDI strong ^_k?MIDI
UIKit strong ^_(OBJC_(META)?CLASS_._)?UI
GameController strong ^_(OBJC_CLASS_._)?GC
CoreHaptics strong ^_(OBJC_CLASS_._)?CH
Network strong ^__?nw_
Security strong ^_k?Sec|^_sec_
END
  [ ! -s "$log/left" ] || { echo "error: $log/first wants what isn't Apple's: $(cat "$log/left")" >&2; return 1; }
}
# A bridge's library, as often as programs use it at a time, of objects and archives that have mbi_bridge_entry. ios/ends.c comes first,
# see there.
dynamic=("$LLVM/ld64.lld" -arch arm64 -platform_version ios 17.4 26.0 -dead_strip -no_fixup_chains -dylib -x -S)
bridge() { # bridge NAME TIMES CONF FILE [OPTION OF THE LINKER]...
  local name=$1 times=$2 conf=$3 log=$out/bridge-$1 n file any with
  shift 3
  local lld=("${dynamic[@]}" -exported_symbol _mbi_bridge_entry -exported_symbol _mast_engine_begin -exported_symbol _mast_engine_leave -exported_symbol _mast_engine_end)
  mkdir -p "$log" "$out/Frameworks" "$out/resources/bridges/$name"
  c -fblocks -fvisibility=hidden -c ios/ends.c -o "$out/ends.o"
  "${lld[@]}" -undefined dynamic_lookup -o "$log/first" "$out/ends.o" "$@"
  apples "$log"
  for ((n = 1; n <= times; n++)); do
    file=$(sed -n 's/^library \(.*\)\.dylib$/\1/p' "$conf")$([ $n = 1 ] || echo "-$n").dylib
    "${lld[@]}" -adhoc_codesign -install_name "@rpath/$file" -o "$out/Frameworks/$file" "$out/ends.o" "$@" "${any[@]}" "${with[@]}"
  done
  cp "$conf" "$out/resources/bridges/$name/bridge.conf"
}
# Mullion, Direct3D on Metal, of src/mullion, see tools/engines.sh. It wants more than the rest does, so it runs only when it is named:
# LIBCXX is Zig's lib folder, which has the sources of C++'s library, METAL_CPP Apple's headers of Metal for C++, LLVM_SOURCE and
# LLVM_BUILT are LLVM 23 and its libraries for iOS, see ios/mullion/llvm.sh, and there are ninja and sqlite3.h. As many programs as
# ENGINES says can use it at a time. The app has to show the licences.
mullion() {
  local made=$PWD/$out/mullion from=src/mullion part
  export LLVM METAL_CPP=${METAL_CPP:?} LIBCXX=${LIBCXX:?} LLVM_SOURCE=${LLVM_SOURCE:?} LLVM_BUILT=${LLVM_BUILT:?} SYSROOT=$PWD/$out/sdk
  mkdir -p "$made" "$SYSROOT/usr" "$out/licences/mullion"
  ln -sfn "$(cd "$DARWIN/any-darwin-any" && pwd)" "$SYSROOT/usr/include"
  python3 ios/mullion/metal-headers.py "$METAL_CPP" "$made/headers"
  python3 ios/mullion/build.py "$from" "$made"
  ninja -C "$made" ${JOBS:+-j "$JOBS"}
  bridge mullion "${ENGINES:-4}" "$from/src/mast/bridge.conf" -force_load "$made/libmullion.a" "$made/libcxx.a" "$LLVM_BUILT"/lib/*.a
  cp "$from/LICENSE" "$from"/docs/licenses/*.txt "$out/licences/mullion/"
  cp "$from/external/nvapi/License.txt" "$out/licences/mullion/nvapi.txt"
  cp "$METAL_CPP/LICENSE.txt" "$out/licences/mullion/metal-cpp.txt"
}
# Mast's own bridges with what iOS has otherwise. mullion makes C++'s library for them, so it runs first. A file in ios/NAME goes in
# place of the one in bridges/NAME that has its name.
native() { # native NAME TIMES [OPTION OF THE COMPILER]...
  local name=$1 times=$2 log=$out/native-$1 library=${LIBCXX:?} file
  shift 2
  [ -e "$out/mullion/libcxx.a" ] || { echo "error: ios/build.sh mullion makes the library of C++, so it runs first" >&2; return 1; }
  rm -rf "$log" && mkdir -p "$log"
  for file in bridges/common/*.cpp bridges/"$name"/*.{cpp,mm} ios/"$name"/*.{c,m,cpp,mm}; do
    if [ -e "$file" ] && { [[ $file = ios/* ]] || [ ! -e "ios/$name/${file##*/}" ]; }; then echo "$file"; fi
  done | LLVM=$LLVM log=$log library=$library xargs -P "${JOBS:-4}" -I{} bash -c 'file=$1; shift; how=(clang)
    case $file in *.cpp|*.mm) how=(clang++ -std=c++20 -nostdinc++ -include "$library/libcxx/include/__config_site" -isystem "$library/libcxx/include");; esac
    [[ $file != *.mm ]] || how+=(-fobjc-arc)
    exec "$LLVM/${how[0]}" "${how[@]:1}" "$@" -c "$file" -o "$log/${file##*/}.o"' _ {} -target arm64-apple-ios17.4 -mcpu=apple-a12 -isysroot "$out/sdk" -O2 \
      -fblocks -fvisibility=hidden -fobjc-runtime=ios-17.0 -DMAST_IOS -DMBI_STRICT -Wall -Werror -Wno-nullability-completeness -Wno-multichar -Wno-four-char-constants \
      -Wno-objc-root-class -Wno-objc-property-no-attribute -I "ios/$name/include" "$@"
  bridge "$name" "$times" "bridges/$name/bridge.conf" "$log"/*.o "$out/mullion/libcxx.a"
}
audio() { native audio "${ENGINES:-8}" -I ios/include; }
input() { native input "${ENGINES:-8}" -I ios/mullion/include -I "$out/mullion/headers"; }
net() { native net "${ENGINES:-8}" -I ios/mullion/include; }
# Videos, by FFmpeg, which is a library of its own, as its LGPL wants that it can be exchanged. FFMPEG_BUILT is what ios/media/ffmpeg.sh
# made. The app has to show the licences.
media() {
  local ffmpeg=${FFMPEG_BUILT:?} log=$out/ffmpeg name keep=() any with
  mkdir -p "$log" "$out/Frameworks" "$out/licences/media"
  for name in $(sed -n '/^#define FF_FUNCTIONS/,/^struct Library/p' bridges/media/core.hpp | grep -o 'X([a-z]*, [A-Za-z_0-9]*)' | sed 's/.*, \(.*\))/\1/' | sort -u) av_log_set_level; do
    keep+=(-u "_$name" -exported_symbol "_$name")
  done
  keep+=(-install_name @rpath/libffmpeg.dylib "$ffmpeg"/lib/lib{avformat,avcodec,swresample,swscale,avutil,dav1d}.a)
  "${dynamic[@]}" -undefined dynamic_lookup -o "$log/first" "${keep[@]}"
  apples "$log"
  "${dynamic[@]}" -adhoc_codesign -o "$out/Frameworks/libffmpeg.dylib" "${keep[@]}" "${any[@]}" "${with[@]}"
  cp "$ffmpeg"/licences/*.txt "$out/licences/media/"
  native media "${ENGINES:-4}" -I "$ffmpeg/include" -I ios/audio/include -I ios/include
}
# ios/test/run.c says what this is: the program for iOS, on Linux, first interpreted and then translated. Ten programs run in one
# process, one after another, and four of them end with much going on.
# The app of ios/app as build/ios/Mast.ipa, not signed: whoever installs it signs it. It has what the parts before it made.
app() {
  local folder=$out/Payload/Mast.app any with part f=System/Library/Frameworks
  rm -rf "$out/Payload" "$out/Mast.ipa" && mkdir -p "$folder" "$out/app"
  "$LLVM/clang" -target arm64-apple-ios17.4 -mcpu=apple-a12 -O2 -fblocks -fobjc-arc -fobjc-runtime=ios-17.0 -isysroot "$out/sdk" -Wall -Werror -Wno-nullability-completeness \
    -Wno-objc-root-class -Wno-objc-property-no-attribute -Wno-objc-property-implementation -DMAST_MAC -I ios/app/include -I ios/include -I ios/input/include -I ios/mullion/include -I "$out/mullion/headers" -I . \
    -c ios/app/main.m -o "$out/app/main.o"
  local lld=("$LLVM/ld64.lld" -arch arm64 -platform_version ios 17.4 26.0 -dead_strip -no_fixup_chains "$out/app/main.o" "$out"/{libmast,runtime,libreaders}.a)
  "${lld[@]}" -undefined dynamic_lookup -o "$out/app/first"
  apples "$out/app"
  "${lld[@]}" -adhoc_codesign -rpath @executable_path/Frameworks -o "$folder/Mast" "${any[@]}" "${with[@]}"
  cp ios/app/{Info.plist,debugger.js} "$folder/"
  cp -R "$out/Frameworks" "$folder/"
  rm -f "$folder"/Frameworks/libengine*.dylib
  cp -R "$out/resources" "$folder/mast"    # not "resources": tools that sign take that name for a Mac bundle's
  rm -rf "$folder/mast/bridges/engine"
  mkdir -p "$folder/licences"
  cp LICENSE third_party_licensing.md "$folder/licences/"
  [ ! -d "$out/licences" ] || cp -R "$out/licences/." "$folder/licences/"
  (cd "$out" && zip -qry Mast.ipa Payload)
}
test() {
  local how part run=() container temporary
  c -c ios/test/main.c -o "$out/test-main.o"
  link "$out/mast-test" "$out/test-main.o"
  aarch64-linux-gnu-gcc -O1 -w -rdynamic -I ios/include ios/test/run.c ios/test/screen.c -o "$out/run" -Wl,--no-as-needed -lm -ldl
  x86_64-w64-mingw32-gcc -O1 -s tests/exit/hello.c -o "$out/hello.exe"
  for part in leaves family; do x86_64-w64-mingw32-gcc -O1 -s "ios/test/$part.c" -o "$out/$part.exe"; done
  c -fvisibility=hidden -c ios/test/engine.c -o "$out/engine.o"
  printf 'library libengine.dylib\ndll mbiengine.dll\n' > "$out/engine.conf"
  bridge engine 2 "$out/engine.conf" "$out/engine.o"
  printf 'LIBRARY mbiengine.dll\nEXPORTS\nCount\nFromThread\nByObject\nWaitForEver\nIsWaiting\nLayer\n' > "$out/engine.def"
  x86_64-w64-mingw32-dlltool -d "$out/engine.def" -l "$out/libengine.a"
  for part in bridged windowed; do x86_64-w64-mingw32-gcc -O1 -s "ios/test/$part.c" "$out/libengine.a" -lgdi32 -o "$out/$part.exe"; done
  [ "$(uname -sm)" = "Linux aarch64" ] || run=(qemu-aarch64 -L /usr/aarch64-linux-gnu)
  { local hello='Hello from Windows, with 0 arguments.\r\n' leaves='Clean memory, 6 handles, 10 bytes.\r\nIt ends.\r\n'
    local family='Three programs: three ids.\r\nTwo at once: 10 and 11.\r\nThrough a pipe: "a child'"'"'s line", 12.\r\nA child of a child: 14.\r\n'
    family+='Suspended: it waits, 13.\r\nTen ended by force.\r\n'
    local bridged='A bridge: call 1, 42 from a thread, 42 by an object.\r\nIts child: call 1, 42 from a thread, 42 by an object.\r\n'
    bridged+='The child ended with 9, and this is call 2.\r\n'
    local windowed='The layer is 300 wide.\r\nDown at 50, 60.\r\nUp.\r\nThe wheel: -120.\r\nKey 41, which makes a.\r\nKey 4D, which makes M.\r\nThe answer is 7.\r\n'
    windowed+='Closed at 120, 110. Its layer is 300 wide.\r\n'
    printf "$hello$leaves$family$bridged$windowed$leaves$bridged$windowed$family$hello"; } > "$out/expected.txt"
  for how in interpreted translated; do
    container=$(mktemp -d)
    # An app's folder for temporary files has a path that is longer than one of a socket may be.
    temporary=$container/temporary/a-folder-with-a-name-as-long-as-that-of-an-app-on-an-iphone-or-an-ipad
    mkdir -p "$temporary"
    env TMPDIR="$temporary" $([ $how = interpreted ] || echo RUN_DEBUGGER=there) "${run[@]}" "$out/run" "$out/mast-test" "$container/c" "$out/resources" \
      "$out/hello.exe" + "$out/leaves.exe" 7 + "$out/family.exe" + "$out/bridged.exe" + "$out/windowed.exe" + "$out/leaves.exe" 8 + \
      "$out/bridged.exe" + "$out/windowed.exe" + "$out/family.exe" + "$out/hello.exe" > "$out/$how.txt" && code=0 || code=$?
    rm -rf "$container"
    cmp "$out/expected.txt" "$out/$how.txt" && [ $code = 42 ] || { echo "error: $how, exit code $code" >&2; return 1; }
    echo "$how: ok"
  done
}

[ $# -gt 0 ] || set -- core readers host resources copies test
for part; do printf '\n== %s\n' "$part"; "$part"; done
