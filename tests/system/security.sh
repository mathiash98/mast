#!/usr/bin/env bash
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# tests/system/security.sh [SIGNED FILE]: keys, TLS with a server and a client of the Mac's openssl on this Mac, and signatures of files,
# see security.cpp. With a signed DLL or program, a copy of it is checked too, which asks the network for certificates.
# `host/build.sh` comes first. MAST_FRAMEWORK names another framework than build's, MAST_OUT another place for what this makes,
# and KIND=i686 makes the program a 32-bit one.
set -euo pipefail
signed=${1:+$(cd "$(dirname "$1")" && pwd)/$(basename "$1")}
cd "$(dirname "$0")/../.."
here=$PWD/tests/system out=${MAST_OUT:-$PWD/build/tests/security}
rm -rf "$out" && mkdir -p "$out"
mast=${MAST_FRAMEWORK:-$PWD/build/mast.framework}/Helpers/mast
${KIND:-x86_64}-w64-mingw32-g++ -s -O2 -Wall -Wno-missing-field-initializers -static "$here/security.cpp" -o "$out/security.exe" \
  -lws2_32 -lbcrypt -lncrypt -lcrypt32 -lsecur32 -lwintrust
export MAST_CONTAINERS="$out/containers" MAST_TRANSLATIONS="$out/translations" MAST_CACHES="$out/caches" MAST_AUDIO=null
cd "$out"
printf '[req]\ndistinguished_name=n\nx509_extensions=x\nprompt=no\n[n]\nCN=localhost\n[x]\nsubjectAltName=DNS:localhost\nextendedKeyUsage=serverAuth\nbasicConstraints=critical,CA:TRUE\nkeyUsage=critical,digitalSignature,keyCertSign\n' > c.conf
/usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -sha256 -days 30 -config c.conf -keyout k.pem -out c.pem 2>/dev/null
/usr/bin/openssl pkcs12 -export -inkey k.pem -in c.pem -passout pass:test -out c.pfx
/usr/bin/openssl ecparam -name secp384r1 -genkey -noout -out d.pem
/usr/bin/openssl req -x509 -new -key d.pem -sha256 -days 30 -subj /CN=someone -out d.crt 2>/dev/null
/usr/bin/openssl pkcs12 -export -inkey d.pem -in d.crt -passout pass:test -out d.pfx
# Chains: a root's certificate that has ended; and a root, one below it, and two whose issuer is only at an address, once in a message.
mkdir ca; : > ca/index; echo 1000 > ca/serial
printf '[ca]\ndefault_ca=h\n[h]\ndatabase=ca/index\nnew_certs_dir=ca\nserial=ca/serial\ndefault_md=sha256\npolicy=any\n[any]\ncommonName=supplied\n' > ca.conf
certificate() { # NAME EXTENSIONS FROM UNTIL HOW-IT-IS-SIGNED...
  /usr/bin/openssl req -new -newkey rsa:2048 -nodes -keyout "$1.key" -out "$1.csr" -subj "/CN=Mast $1" 2>/dev/null
  printf "$2" > "$1.ext"
  /usr/bin/openssl ca -batch -notext -config ca.conf -in "$1.csr" -out "$1.pem" -extfile "$1.ext" -startdate "$3" -enddate "$4" "${@:5}" 2>/dev/null
  /usr/bin/openssl x509 -in "$1.pem" -outform der -out "$1.der"
}
certificate ended 'basicConstraints=critical,CA:TRUE\n' 200101000000Z 200201000000Z -selfsign -keyfile ended.key
from=$(date -u -v-2d +%y%m%d%H%M%SZ) until=$(date -u -v+30d +%y%m%d%H%M%SZ) issuers=$((40000 + RANDOM % 9000))
certificate root 'basicConstraints=critical,CA:TRUE\n' $from $until -selfsign -keyfile root.key
certificate inter 'basicConstraints=critical,CA:TRUE\n' $from $until -cert root.pem -keyfile root.key
for name in alone:der bundled:p7c; do
  certificate ${name%:*} "extendedKeyUsage=serverAuth\nsubjectAltName=DNS:mast.test,IP:::1\nbasicConstraints=CA:FALSE\nauthorityInfoAccess=caIssuers;URI:http://127.0.0.1:$issuers/inter.${name#*:}\n" $from $until -cert inter.pem -keyfile inter.key
done
mkdir issuers; mv inter.der issuers; cp issuers/inter.der .
/usr/bin/openssl crl2pkcs7 -nocrl -certfile root.pem -certfile inter.pem -outform der -out issuers/inter.p7c
python3 -m http.server --bind 127.0.0.1 --directory issuers $issuers > issuers.log 2>&1 &
giver=$!
port=$((20000 + RANDOM % 20000))
/usr/bin/openssl s_server -accept $port -key k.pem -cert c.pem -www >/dev/null 2>&1 &
server=$!
trap 'kill $server $giver 2>/dev/null' EXIT
sleep 1
failed=0
run() { echo "$1"; if timeout 100 "$mast" run "$out/security.exe" "$@" | tee "$out/$1.txt" && grep -q "^$1: done, 0 failed" "$out/$1.txt"; then echo "  ok"; else echo "  FAILED"; failed=$((failed + 1)); fi; }
run keys
run tls $port
run both
run chains
# Asked for once each: not when the program forbids it, and not again.
[ "$(grep -c 'GET /inter' issuers.log)" = 2 ] || { echo "  the issuers were asked for otherwise:"; cat issuers.log; failed=$((failed + 1)); }
run learned
# The other way about: a server in the program, and openssl's client with a certificate.
port=$((port + 1))
run serve $port &
serving=$!
sleep 4
for version in tls1_2 tls1_3; do
  said=$( (echo hello; sleep 1) | timeout 20 /usr/bin/openssl s_client -connect 127.0.0.1:$port -$version -cert d.crt -key d.pem -quiet 2>/dev/null) || true
  [ "$said" = "someone said hello by $([ $version = tls1_2 ] && echo 400 || echo 1000)" ] || { echo "  $version: \"$said\""; failed=$((failed + 1)); }
done
wait $serving
grep -q "^serve: done, 0 failed" "$out/serve.txt" || failed=$((failed + 1))
if [ -n "$signed" ]; then cp "$signed" "$out/signed.dll"; run signatures signed.dll; else run signatures; fi
[ "$failed" = 0 ] && echo "security: passed" || { echo "security: $failed failed"; exit 1; }
