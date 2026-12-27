#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/launching/run.sh: a program opened where it lies gets an app of the Mac's, which goes when the program does and doesn't come back
# after a person took it away, until the program is a new one. Launchers' games get apps too, that start through the launcher.
# See host/bundles.m, host/launchers.m and host/app.m. Everything is in folders of the test's own, and launchd isn't told of any.
set -uo pipefail
cd "$(dirname "$0")/../.."
out=${OUT:-$PWD/build/tests/launching}
rm -rf "${out:?}" && mkdir -p "$out/Downloads" "$out/Other"
out=$(realpath "$out")
export MAST_CONTAINERS="$out/containers" MAST_BUNDLES="$out/apps" MAST_AGENTS="$out/agents" MAST_TRANSLATIONS="$out/translations" MAST_CACHES="$out/caches"
export MAST_AUDIO=null MAST_LOGS=none MAST_CHOICES=none MAST_APP_LOG="$out/app.log" MAST_NO_TRASH=1 MAST_TRASH="$out/Trash" MAST_BUNDLES_LOG="$out/bundles.log"
framework=${MAST_FRAMEWORK:-$(cd "$(dirname "${MAST:-$PWD/build/mast.framework/Helpers/mast}")/.." && pwd)}
mast=$framework/Helpers/mast app=${MAST_APP:-$(dirname "$framework")/Mast.app}/Contents/MacOS/Mast bad=0
fail() { echo "FAIL: $*"; bad=1; }
says() { [ -d "$MAST_BUNDLES/$2.app" ] || fail "$1: no app $2: $(ls "$MAST_BUNDLES" 2>/dev/null | tr '\n' '|')"; }
none() { [ ! -d "$MAST_BUNDLES/$2.app" ] || fail "$1: the app $2 is there"; }
opens() { rm -f "$MAST_APP_LOG"; MAST_APP_OPEN="$1" MAST_OPEN_ANSWER="${2:-open}" perl -e 'alarm 60; exec { $ARGV[0] } @ARGV' "$app" || fail "Mast.app ended with $?"; }
key() { plutil -extract "$2" raw "$MAST_BUNDLES/$1.app/Contents/Info.plist" 2> /dev/null; }

build() { # NAME PRODUCT
  printf '1 ICON "%s"\n1 VERSIONINFO\nBEGIN\nBLOCK "StringFileInfo"\nBEGIN\nBLOCK "040904b0"\nBEGIN\nVALUE "ProductName", "%s"\nEND\nEND\nEND\n' "$out/icon.ico" "$2" > "$out/$1.rc"
  x86_64-w64-mingw32-windres "$out/$1.rc" "$out/$1.o" && x86_64-w64-mingw32-gcc -O2 -Wall -static -mwindows tests/launching/game.c "$out/$1.o" -o "$out/$1.exe" -ldinput8 -ldxguid -lole32 -luuid || exit 1
}
python3 - "$out/icon.ico" <<'PY'
import struct, sys, zlib
n = 256
rows = b''.join(b'\0' + bytes((x, y, 160, 255)[c] for x in range(n) for c in range(4)) for y in range(n))
part = lambda k, d: struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d))
png = b'\x89PNG\r\n\x1a\n' + part(b'IHDR', struct.pack('>IIBBBBB', n, n, 8, 6, 0, 0, 0)) + part(b'IDAT', zlib.compress(rows)) + part(b'IEND', b'')
open(sys.argv[1], 'wb').write(struct.pack('<HHH', 0, 1, 1) + struct.pack('<BBBBHHII', 0, 0, 0, 0, 1, 32, len(png), 22) + png)
PY
build game "Test Game"; build setup "Other Program"

# A downloaded program: asked about once, and its app has its name, its icon and what it is.
download() { rm -f "$2"; cp "$1" "$2"; xattr -w com.apple.quarantine '0081;65000000;Test Browser;11111111-2222-3333-4444-555555555555' "$2"; }
game=$out/Downloads/game.exe
download "$out/game.exe" "$game"
opens "$game" cancel
grep -q "^refused" "$MAST_APP_LOG" && ! grep -q "^started" "$MAST_APP_LOG" || fail "a program that was refused: $(cat "$MAST_APP_LOG")"
none refused "Test Game"
opens "$game"
grep -q "^unsigned" "$MAST_APP_LOG" && grep -q "^ended 0" "$MAST_APP_LOG" && grep -q "^app 0" "$MAST_APP_LOG" || fail "the first start: $(cat "$MAST_APP_LOG")"
says first "Test Game"
[ "$(key "Test Game" MastProgram)" = "$game" ] && [ "$(key "Test Game" MastGame)" = true ] && [ "$(key "Test Game" MastKind)" = own ] || fail "the app's facts"
[ "$(sips -g pixelWidth "$MAST_BUNDLES/Test Game.app/Contents/Resources/icon.icns" 2> /dev/null | awk '/pixelWidth/ {print $2}')" -ge 256 ] || fail "the app's icon"
codesign --verify --strict "$MAST_BUNDLES/Test Game.app" || fail "the app's signature"
opens "$game"
! grep -q "signed" "$MAST_APP_LOG" || fail "asked again"
grep -q "Downloads" "$MAST_AGENTS/framework.mast.apps.plist" || fail "the folder isn't watched"

# As the Finder does it: the file comes as an event, ahead of the app's own start. MAST_TEST_ALONE leaves it out, as the Mac gets to know the
# app by it.
if [ -n "${MAST_TEST_ALONE:-}" ]; then echo "launching: not opened as the Finder does it"
elif ! plutil -extract CFBundleDocumentTypes raw "${app%/MacOS/*}/Info.plist" > /dev/null 2>&1; then
  echo "launching: this Mast.app leaves programs to another, as the one for tests of the build for Rosetta 2 does: not opened as the Finder does it"
elif launchctl print "gui/$(id -u)" > /dev/null 2>&1; then
  for f in "$game"; do
    rm -f "$MAST_APP_LOG"
    set --; for v in MAST_CONTAINERS MAST_BUNDLES MAST_AGENTS MAST_TRANSLATIONS MAST_CACHES MAST_AUDIO MAST_LOGS MAST_CHOICES MAST_APP_LOG MAST_NO_TRASH MAST_TRASH MAST_BUNDLES_LOG; do set -- "$@" --env "$v=${!v}"; done
    perl -e 'alarm 60; exec @ARGV' open -n -g -W "$@" --env MAST_OPEN_ANSWER=open -a "${app%/Contents/*}" "$f"
    grep -q "^started" "$MAST_APP_LOG" && grep -q "^ended 0" "$MAST_APP_LOG" || fail "opened as the Finder does it: $(cat "$MAST_APP_LOG" 2> /dev/null)"
  done
fi

# A game that comes from no launcher, with what it needs beside its folder. The installer's signature is none, so it works for this game
# alone. Without an answer nothing is asked, and nothing runs.
part() { x86_64-w64-mingw32-gcc -O2 -Wall "$@" || exit 1; }
own=$out/Games/Folder\ Game; mkdir -p "$own/Release/Binaries" "$own/_Redist/OpenAL"; own=$own/Release/Binaries/game.exe redist=$out/Games/Folder\ Game/_Redist/OpenAL
part -shared tests/launching/addon.c -o "$redist/payload.bin"
printf 'LIBRARY OpenAL32.dll\nEXPORTS\nalGetError\n' > "$out/openal.def"; x86_64-w64-mingw32-dlltool -d "$out/openal.def" -l "$out/openal.a"
part -mwindows -DGAME tests/launching/addon.c "$out/openal.a" -o "$own"
part -mwindows -DGAME -DLAUNCHER tests/launching/addon.c -o "$out/Games/Folder Game/Release/Binaries/start.exe"
printf '1 VERSIONINFO\nBEGIN\nBLOCK "StringFileInfo"\nBEGIN\nBLOCK "040904b0"\nBEGIN\nVALUE "CompanyName", "Creative Labs Inc."\nVALUE "ProductName", "OpenAL Installer"\nEND\nEND\nEND\n' > "$out/oal.rc"
x86_64-w64-mingw32-windres "$out/oal.rc" "$out/oal.o" && part -mwindows -DINSTALLER tests/launching/addon.c "$out/oal.o" -o "$redist/setup.exe"
runs() { [ "$(cat "$redist/runs.txt" 2> /dev/null | wc -l | tr -d ' ')" = "$2" ] || fail "$1: the installer ran $(cat "$redist/runs.txt" 2> /dev/null | wc -l) times, not $2"; }
heard() { grep -q "$2" "$MAST_APP_LOG" || fail "$1: no $2 in: $(cat "$MAST_APP_LOG")"; }
opens "$own"; heard "a game without OpenAL" "^missing 0 OpenAL32.dll .*/game.exe$"; heard "a game without OpenAL" "^doubts 1 openal32.dll$"; runs "nobody said yes" 0
# What it needs too and has no installer for is said with the first question.
printf 'LIBRARY MSVCP90.dll\nEXPORTS\n_Nothing\n' > "$out/older.def"; x86_64-w64-mingw32-dlltool -d "$out/older.def" -l "$out/older.a"
part -mwindows -DGAME -DOLDER tests/launching/addon.c "$out/openal.a" "$out/older.a" -o "${own%/*}/older.exe"
opens "${own%/*}/older.exe"; heard "a game without Visual C++ 2008" "^doubts 1 openal32.dll$"; heard "a game without Visual C++ 2008" "^without 0 msvcp90.dll$"
# Asked once for each version of the program.
opens "$own"; ! grep -q "^doubts" "$MAST_APP_LOG" || fail "asked again: $(cat "$MAST_APP_LOG")"
touch -t 202601010101 "$own"
MAST_ADDON_ANSWER=cancel opens "$own"; heard cancelled "^cancelled"; ! grep -q "^started" "$MAST_APP_LOG" || fail "started after Cancel"; runs cancelled 0
# One that fails is run once, and the person is told.
touch "$redist/fail"; MAST_ADDON_ANSWER=install opens "$own"
heard "an installer that fails" "^noaddon 5 "; heard "an installer that fails" "^missing 0 OpenAL32.dll"; runs "one that fails" 1
opens "$own"; runs "one that failed, by itself" 1
# A program that another one starts says so too. Its own window may have been there long.
opens "$out/Games/Folder Game/Release/Binaries/start.exe"; heard "started by another program" "^missing 0 OpenAL32.dll .*/game.exe$"
rm "$redist/fail"; touch -t 202601010102 "$own"; MAST_ADDON_ANSWER=install opens "$own"
heard installed "^addon 3010 "; heard installed "^ended 0 "; runs installed 2
touch -t 202601010103 "$own"; MAST_ADDON_ANSWER=install opens "$own"; heard "there already" "^ended 0 "; runs "there already" 2
[ ! -e "$MAST_CONTAINERS/shared/Windows/System32/OpenAL32.dll" ] || fail "an installer that nobody signed got to every program"

# Its app in the Trash: what it saved stays unless the person says so, then it can be put back, and not while a program uses it.
id=$("$mast" inspect "$own" | awk '/^container/ {print $2}'); place=$MAST_CONTAINERS/$id; echo mine > "$place/saved.txt"
mkdir -p "$MAST_TRASH/Folder.app/Contents"
printf '<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0"><dict><key>CFBundleIdentifier</key><string>test.folder</string><key>CFBundleName</key><string>Folder</string><key>MastKind</key><string>own</string><key>MastProgram</key><string>%s</string><key>MastContainer</key><string>%s</string></dict></plist>\n' "$own" "$id" > "$MAST_TRASH/Folder.app/Contents/Info.plist"
cp "$place/.mast.bundles" "$out/list" 2> /dev/null || : > "$out/list"
printf 'app\t%s\ttest.other\t1\town\n' "$MAST_TRASH/Folder.app" > "$place/.mast.bundles"
MAST_TRASH_ANSWER=trash opens "$out/setup.exe"; heard "another app is there" "^kept 1 $id"; [ -e "$place/saved.txt" ] || fail "another app's files went"
grep "^gone" "$out/list" > "$place/.mast.bundles"
perl -e 'use Fcntl ":flock"; open F, "<", shift or die; flock F, LOCK_SH; sleep 60' "$place/.mast.registry" & holder=$!
sleep 1; MAST_TRASH_ANSWER=trash opens "$out/setup.exe"; heard "a container in use" "^kept 2 $id"; [ -e "$place/saved.txt" ] || fail "a container in use went"
kill $holder; wait $holder 2> /dev/null
cp -R "$place" "$out/kept-container"
MAST_TRASH_ANSWER=trash opens "$out/setup.exe"; heard trashed "^trashed 0 $id"; [ -e "$MAST_TRASH/$id/saved.txt" ] && [ ! -e "$place" ] || fail "not in the Trash"
rm -r "$MAST_TRASH/$id"; mv "$out/kept-container" "$place"
MAST_TRASH_ANSWER=keep opens "$out/setup.exe"; heard kept "^kept 0 $id"; [ -e "$place/saved.txt" ] || fail "kept, but gone"
MAST_TRASH_ANSWER=trash opens "$out/setup.exe"; ! grep -q "$id" "$MAST_APP_LOG" || fail "asked about the Trash twice"
rm -r "$MAST_TRASH/Folder.app"

# A selection: one that can't start doesn't keep the next from its turn, and add-ons for every program run one after another.
opens "$out/nothing.exe
$out/setup.exe"; heard "the second of two" "^started 0 $out/setup.exe$"
cp -R "$redist" "$out/Second"
MAST_SHARE_ANSWER=all opens "$redist/setup.exe
$out/Second/setup.exe"
[ "$(grep -E "^(started|ended)" "$MAST_APP_LOG" | cut -d' ' -f1 | tr '\n' ' ')" = "started ended started ended " ] || fail "two add-ons at once: $(cat "$MAST_APP_LOG")"
rm -f "$MAST_CONTAINERS/shared/Windows/System32/OpenAL32.dll"

# A shortcut's own folder to start in.
"$mast" run "$out/setup.exe" /shortcut || fail "a program that makes a shortcut"
"$mast" apps update; says "a shortcut" "Fifth Game"
rm -f "$MAST_APP_LOG"; perl -e 'alarm 60; exec { $ARGV[0] } @ARGV' "$MAST_BUNDLES/Fifth Game.app/Contents/MacOS/mast-stub"
[ "$(cat "$MAST_CONTAINERS"/*/Users/Public/where.txt 2> /dev/null)" = 'C:\Games\Fifth' ] || fail "the shortcut's folder: $(cat "$MAST_CONTAINERS"/*/Users/Public/where.txt) $(cat "$MAST_APP_LOG")"

# The app starts it.
rm -f "$game.log" "$MAST_APP_LOG"; perl -e 'alarm 60; exec { $ARGV[0] } @ARGV' "$MAST_BUNDLES/Test Game.app/Contents/MacOS/mast-stub"
[ "$(tr -d '\r' < "$game.log")" = "[]" ] || fail "the app didn't start the program: $(cat "$MAST_APP_LOG")"

# Moved, it keeps an app; deleted, it has none.
mv "$game" "$out/Other/game.exe"; "$mast" apps update
[ "$(key "Test Game" MastProgram)" = "$out/Other/game.exe" ] || fail "the app of a program that was moved: $(key "Test Game" MastProgram)"
rm "$out/Other/game.exe"; "$mast" apps update
none deleted "Test Game"
[ ! -e "$MAST_AGENTS/framework.mast.apps.plist" ] || fail "launchd still watches: $(cat "$MAST_AGENTS/framework.mast.apps.plist")"

# Taken away by a person, the app stays away, but for a new download.
download "$out/game.exe" "$game"; opens "$game"; says again "Test Game"
rm -r "$MAST_BUNDLES/Test Game.app"; opens "$game"; none "taken away" "Test Game"
"$mast" apps update; none "taken away, later" "Test Game"
sleep 1; download "$out/game.exe" "$game"; opens "$game"; says "a new download" "Test Game"

# An installer gets none, nor does a program that lies in a container.
download "$out/setup.exe" "$out/Downloads/other-setup.exe"; opens "$out/Downloads/other-setup.exe"; none installer "Other Program"

# Steam's games, in its own library and in one on another letter. steam.exe is the test's program here.
id=$("$mast" run "$out/setup.exe"; "$mast" containers | awk '{print $1}' | while read -r i; do [ -d "$MAST_CONTAINERS/$i" ] && echo "$i"; done | tail -1)
place=$MAST_CONTAINERS/$id steam="$MAST_CONTAINERS/$id/Program Files (x86)/Steam" library=$out/Library
mkdir -p "$steam/steamapps/common/First" "$library/steamapps/common/Second Game/bin" "$library/steamapps/common/Steamworks Shared"
cp "$out/setup.exe" "$steam/steam.exe"; cp "$out/game.exe" "$library/steamapps/common/Second Game/bin/secondgame.exe"
printf 'H\t\t%s\n' "$library" >> "$place/.mast.grants"
printf '"libraryfolders"\n{\n\t"0"\n\t{\n\t\t"path"\t\t"C:\\\\Program Files (x86)\\\\Steam"\n\t}\n\t"1"\n\t{\n\t\t"path"\t\t"H:\\\\Library"\n\t\t"apps" { "20" "1" }\n\t}\n}\n' > "$steam/steamapps/libraryfolders.vdf"
manifest() { printf '"AppState"\n{\n\t"appid"\t\t"%s"\n\t"name"\t\t"%s"\n\t"StateFlags"\t\t"%s"\n\t"installdir"\t\t"%s"\n}\n' "$2" "$3" "$4" "$5" > "$1/steamapps/appmanifest_$2.acf"; }
manifest "$steam" 10 "First: The \\\"Game\\\"" 4 First
manifest "$library" 20 "Second Game" 1026 "Second Game"
manifest "$library" 228980 "Steamworks Common Redistributables" 4 "Steamworks Shared"
"$mast" apps update
says steam 'First- The "Game"'; none "not all there" "Second Game"; none tools "Steamworks Common Redistributables"
manifest "$library" 20 "Second Game" 4 "Second Game"; "$mast" apps update; says "all there" "Second Game"
[ -s "$MAST_BUNDLES/Second Game.app/Contents/Resources/icon.icns" ] || fail "a game's icon"
grep -q "$library/steamapps" "$MAST_AGENTS/framework.mast.apps.plist" || fail "the library isn't watched"
rm -f "$MAST_APP_LOG"; perl -e 'alarm 60; exec { $ARGV[0] } @ARGV' "$MAST_BUNDLES/Second Game.app/Contents/MacOS/mast-stub"
[ "$(tr -d '\r' < "$steam/steam.exe.log")" = "[-silent -applaunch 20]" ] || fail "Steam got: $(cat "$steam/steam.exe.log" "$MAST_APP_LOG")"
manifest "$library" 20 "Second Game" 1026 "Second Game"; "$mast" apps update; says "during an update" "Second Game"
rm -r "$MAST_BUNDLES/Second Game.app"; manifest "$library" 20 "Second Game" 4 "Second Game"; "$mast" apps update; none "a game's app taken away" "Second Game"
"$mast" apps add steam:20 || fail "apps add steam:20"; says "asked for" "Second Game"
! "$mast" apps add steam:99 2> /dev/null || fail "an app of a game that isn't there"
# Not by themselves, but when asked for; and by themselves again later.
printf 'choices 1\napps off\ngame\n' > "$out/off.conf"
rm -r "$MAST_BUNDLES/Second Game.app"; MAST_CHOICES="$out/off.conf" "$mast" apps update; none "turned off" "Second Game"; says "turned off, those there stay" 'First- The "Game"'
MAST_CHOICES="$out/off.conf" "$mast" apps add steam:20; says "turned off, asked for" "Second Game"
rm -r "$MAST_BUNDLES/Second Game.app"; MAST_CHOICES="$out/off.conf" "$mast" apps update; "$mast" apps update; says "turned on again" "Second Game"
rm -r "$MAST_BUNDLES/Second Game.app"; "$mast" apps update; none "taken away again" "Second Game"
rm -r "$library/steamapps/common/Second Game"; rm "$library/steamapps/appmanifest_20.acf"; "$mast" apps update
sleep 1; mkdir -p "$library/steamapps/common/Second Game"; manifest "$library" 20 "Second Game" 4 "Second Game"; "$mast" apps update; says "installed again" "Second Game"
rm -r "$library/steamapps/common/Second Game"; rm "$library/steamapps/appmanifest_20.acf"; "$mast" apps update; none uninstalled "Second Game"
says "the other game" 'First- The "Game"'

# A launcher whose shortcuts are links with a scheme of its own: its program gets the link.
mkdir -p "$place/Program Files/Fourth"; cp "$out/setup.exe" "$place/Program Files/Fourth/launcher.exe"
"$mast" run "$place/Program Files/Fourth/launcher.exe" /link || fail "the scheme"
says link "Fourth Game"; rm -f "$place/Program Files/Fourth/launcher.exe.log"
perl -e 'alarm 60; exec { $ARGV[0] } @ARGV' "$MAST_BUNDLES/Fourth Game.app/Contents/MacOS/mast-stub"
[ "$(tr -d '\r' < "$place/Program Files/Fourth/launcher.exe.log")" = "[open testplay://launch/635/0]" ] || fail "the launcher got: $(cat "$place/Program Files/Fourth/launcher.exe.log")"
rm "$place/Users/User/Desktop/Fourth Game.url"; "$mast" run "$place/Program Files/Fourth/launcher.exe"; none "its shortcut deleted" "Fourth Game"

# Epic's games.
epic="$place/ProgramData/Epic/EpicGamesLauncher/Data/Manifests" portal="$place/Program Files (x86)/Epic Games/Launcher/Portal/Binaries/Win64"
mkdir -p "$epic" "$portal" "$place/Program Files/Epic Games/Third"; cp "$out/setup.exe" "$portal/EpicGamesLauncher.exe"
printf '{"DisplayName":"Third Game","AppName":"Fern","CatalogNamespace":"space","CatalogItemId":"item","InstallLocation":"C:\\\\Program Files\\\\Epic Games\\\\Third","LaunchExecutable":"third.exe","bIsIncompleteInstall":false}' > "$epic/a.item"
"$mast" apps update; says epic "Third Game"
perl -e 'alarm 60; exec { $ARGV[0] } @ARGV' "$MAST_BUNDLES/Third Game.app/Contents/MacOS/mast-stub"
[ "$(tr -d '\r' < "$portal/EpicGamesLauncher.exe.log")" = "[com.epicgames.launcher://apps/space%3Aitem%3AFern?action=launch&silent=true]" ] || fail "Epic's launcher got: $(cat "$portal/EpicGamesLauncher.exe.log")"
"$mast" apps | grep -q "^game.*Third Game.app.*epic:Fern$" || fail "mast apps: $("$mast" apps)"
[ $bad = 0 ] && echo "launching: passed"
exit $bad
