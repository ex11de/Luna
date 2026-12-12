#!/bin/sh
# Calls Native.patchApk (JNI) on a PC JVM and verifies the signed result with Google's apksigner.
# Needs: g++, a JDK (javac), openssl, zlib headers, apksigner. Input: a test APK made by the caller.
# Usage: scripts/run-jni-check.sh INPUT.apk
set -eu
cd "$(dirname "$0")/.."
IN=${1:?usage: run-jni-check.sh INPUT.apk}
OUT=${LUMEN_BUILD_DIR:-build/jni}
JH=${JAVA_HOME:-$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")}
mkdir -p "$OUT/classes" "$OUT/lib"
javac -nowarn -d "$OUT/classes" app/src/main/java/org/lumen/client/Native.java app/src/main/java/org/lumen/client/launcher/ApkSigner.java tools/jni_host_test/PatchHostTest.java
g++ -std=c++20 -O1 -shared -fPIC -Wall -Wextra -Icore/include -Iapp/src/main/cpp -I"$JH/include" -I"$JH/include/linux" \
  tools/jni_host_test/HostJni.cpp app/src/main/cpp/apk/apk_jni.cpp core/src/apk/*.cpp -lz -o "$OUT/lib/liblumen.so"
openssl req -x509 -newkey rsa:2048 -nodes -keyout "$OUT/key.pem" -out "$OUT/cert.pem" -days 3650 -subj "/CN=Lumen Test" 2>/dev/null
openssl x509 -in "$OUT/cert.pem" -outform DER -out "$OUT/cert.der"
openssl pkey -in "$OUT/key.pem" -pubout -outform DER -out "$OUT/pub.der"
openssl pkcs8 -topk8 -nocrypt -in "$OUT/key.pem" -outform DER -out "$OUT/key.pk8"
head -c 1000 /dev/urandom > "$OUT/liblumen_fake.so"
java -Djava.library.path="$OUT/lib" -cp "$OUT/classes" PatchHostTest "$IN" "$OUT/patched.apk" \
  experimental/patch-flow/loader.dex "$OUT/liblumen_fake.so" "$OUT/key.pk8" "$OUT/cert.der" "$OUT/pub.der"
echo "--- apksigner (base):"
apksigner verify --verbose --min-sdk-version 29 "$OUT/patched.apk" | head -3
echo "--- apksigner (split, re-signed only):"
apksigner verify --min-sdk-version 29 "$OUT/patched.apk.split" && echo Verifies
