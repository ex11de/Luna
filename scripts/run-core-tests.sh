#!/usr/bin/env sh
# Builds and runs the core unit tests on the host (no CMake, no Android needed).
# Usage: scripts/run-core-tests.sh            (uses g++ or $CXX, with ASan + UBSan)
#        SANITIZE=0 scripts/run-core-tests.sh (plain build)
set -eu
cd "$(dirname "$0")/.."
CXX="${CXX:-g++}"
OUT="${OUT:-build/host}"
mkdir -p "$OUT"
FLAGS="-std=c++20 -O1 -g -Wall -Wextra -Wpedantic -Werror -Icore/include -Iapp/src/main/cpp"
if [ "${SANITIZE:-1}" = "1" ]; then
  FLAGS="$FLAGS -fsanitize=address,undefined -fno-sanitize-recover=undefined"
fi
# shellcheck disable=SC2086
"$CXX" $FLAGS core/src/*.cpp core/src/ui/*.cpp core/src/pack/*.cpp core/src/ai/*.cpp core/src/hook/*.cpp core/src/modules/*.cpp core/src/apk/*.cpp core/tests/*.cpp app/src/main/cpp/demo/demo_modules.cpp -o "$OUT/core_tests" -lz
"$OUT/core_tests"
