#!/bin/sh
# Touch handling of the menu on the real Dear ImGui (no GPU, no Android). Needs: g++, curl.
# Dear ImGui is fetched (same version as app/src/main/cpp/CMakeLists.txt).
set -eu
cd "$(dirname "$0")/.."
OUT=${LUMEN_BUILD_DIR:-build/menu}
IMGUI_VERSION=1.91.6
mkdir -p "$OUT"
if [ ! -d "$OUT/imgui-$IMGUI_VERSION" ]; then
  curl -sSL -o "$OUT/imgui.tgz" "https://github.com/ocornut/imgui/archive/refs/tags/v$IMGUI_VERSION.tar.gz"
  tar xzf "$OUT/imgui.tgz" -C "$OUT"
fi
IM="$OUT/imgui-$IMGUI_VERSION"
APP=app/src/main/cpp
FLAGS="-std=c++20 -O1 -g -DIMGUI_USER_CONFIG='\"lumen_imconfig.h\"' -Icore/include -I$APP -I$APP/ui -I$IM"
# Dear ImGui itself is built once and without sanitizers (third-party code).
if [ ! -f "$OUT/imgui.a" ]; then
  for f in imgui imgui_draw imgui_tables imgui_widgets; do
    eval g++ $FLAGS -c "$IM/$f.cpp" -o "$OUT/$f.o"
  done
  ar rcs "$OUT/imgui.a" "$OUT"/imgui*.o
fi
eval g++ $FLAGS -Wall -Wextra -Wpedantic -fsanitize=address,undefined \
  tools/menu_check.cpp $APP/ui/menu_view.cpp $APP/demo/demo_modules.cpp \
  core/src/*.cpp core/src/ui/*.cpp core/src/pack/*.cpp core/src/ai/*.cpp core/src/modules/*.cpp core/src/hook/*.cpp core/src/apk/*.cpp \
  "$OUT/imgui.a" -lz -o "$OUT/menu_check"
"$OUT/menu_check"
