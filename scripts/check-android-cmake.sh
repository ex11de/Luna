#!/bin/sh
# Configures the app's CMake project with CMake 3.22.1, the version Gradle uses on the build server.
# A newer CMake on a PC accepts things 3.22.1 rejects (this already cost one failed build).
# Needs: python3 with venv, clang++, ninja. Downloads CMake 3.22.1 from PyPI and Dear ImGui from GitHub.
set -eu
cd "$(dirname "$0")/.."
VENV=${LUMEN_CMAKE_VENV:-build/cmake322}
BUILD=${LUMEN_BUILD_DIR:-build/android-cmake}
if [ ! -x "$VENV/bin/cmake" ]; then
  python3 -m venv "$VENV"
  "$VENV/bin/pip" install -q cmake==3.22.1
fi
"$VENV/bin/cmake" --version | head -1
rm -rf "$BUILD"
"$VENV/bin/cmake" -S app/src/main/cpp -B "$BUILD" -G Ninja -DLUMEN_VERSION=0.1.0 -DANDROID=ON -DCMAKE_CXX_COMPILER="${CXX:-clang++}"
echo "configure OK with CMake 3.22.1"
