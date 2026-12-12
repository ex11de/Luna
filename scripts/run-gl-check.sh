#!/bin/sh
# Runs the real GL code on a software OpenGL ES 3 context (Mesa llvmpipe) and checks pixels.
# Needs: g++, curl, libegl-dev libgles-dev libegl-mesa0 libgl1-mesa-dri. Dear ImGui is fetched
# (same version as app/src/main/cpp/CMakeLists.txt). Optional argument: directory for screenshots (.ppm).
set -eu
cd "$(dirname "$0")/.."
OUT=${LUMEN_BUILD_DIR:-build/gl}
IMGUI_VERSION=1.91.6
mkdir -p "$OUT"
if [ ! -d "$OUT/imgui-$IMGUI_VERSION" ]; then
  curl -sSL -o "$OUT/imgui.tgz" "https://github.com/ocornut/imgui/archive/refs/tags/v$IMGUI_VERSION.tar.gz"
  tar xzf "$OUT/imgui.tgz" -C "$OUT"
fi
IM="$OUT/imgui-$IMGUI_VERSION"
APP=app/src/main/cpp
COMMON="-std=c++20 -O1 -Wall -Wextra -Wpedantic -DIMGUI_USER_CONFIG='\"lumen_imconfig.h\"' -DIMGUI_IMPL_OPENGL_ES3 -Icore/include -I$APP -I$APP/ui -I$IM -I$IM/backends"
IMGUI_SRC="$IM/imgui.cpp $IM/imgui_draw.cpp $IM/imgui_tables.cpp $IM/imgui_widgets.cpp $IM/backends/imgui_impl_opengl3.cpp"
CORE_SRC="core/src/*.cpp core/src/ui/*.cpp core/src/pack/*.cpp core/src/ai/*.cpp core/src/modules/*.cpp core/src/hook/*.cpp core/src/apk/*.cpp"
# 1) zoom pass and HUD on their own
eval g++ $COMMON tools/gl_check.cpp $APP/render/zoom_pass.cpp $APP/ui/hud_view.cpp $APP/ui/imgui_platform.cpp $IMGUI_SRC $CORE_SRC -lEGL -lGLESv2 -lz -o "$OUT/gl_check"
# 2) the in-game path: this program plays the game, the real FrameHook is installed on its eglSwapBuffers import
eval g++ $COMMON tools/game_check.cpp $APP/game/frame_hook.cpp $APP/render/zoom_pass.cpp $APP/ui/hud_view.cpp $APP/ui/imgui_platform.cpp $IMGUI_SRC $CORE_SRC -lEGL -lGLESv2 -lz -o "$OUT/game_check"
export EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1
"$OUT/gl_check" "$@"
"$OUT/game_check"
