# SPDX-License-Identifier: AGPL-3.0-only
cmake_minimum_required(VERSION 3.22)
project(lumen LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT DEFINED LUMEN_VERSION)
  set(LUMEN_VERSION "0.1.0")
endif()

# ---- core (platform independent) ------------------------------------------
set(LUMEN_BUILD_TESTS OFF CACHE BOOL "" FORCE)
# app/src/main/cpp -> repository root is four levels up
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../core ${CMAKE_CURRENT_BINARY_DIR}/core)

# ---- Dear ImGui (fetched at configure time, pinned to a release tag) --------
# Supply-chain note: pin the archive by hash once you have downloaded it:
#   URL_HASH SHA256=<value printed by `sha256sum v1.91.6.tar.gz`>
# Gradle builds with CMake 3.22.1. Do not use keywords newer than that here: 3.22 does not know
# DOWNLOAD_EXTRACT_TIMESTAMP (3.24+) and reads it as one more URL, which fails the configure step.
# Check with scripts/check-android-cmake.sh, which uses exactly 3.22.1.
include(FetchContent)
if(POLICY CMP0135)  # 3.24+: take the extraction time as "now" (this check is false on 3.22)
  cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(imgui
  URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.6.tar.gz)
FetchContent_MakeAvailable(imgui)

add_library(lumen_imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(lumen_imgui PUBLIC
  ${imgui_SOURCE_DIR}
  ${imgui_SOURCE_DIR}/backends
  ${CMAKE_CURRENT_SOURCE_DIR}/ui)  # lumen_imconfig.h
target_compile_definitions(lumen_imgui PUBLIC
  "IMGUI_USER_CONFIG=\"lumen_imconfig.h\""
  IMGUI_IMPL_OPENGL_ES3)
set_target_properties(lumen_imgui PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(lumen_imgui PUBLIC GLESv3)

# ---- liblumen.so ------------------------------------------------------------
add_library(lumen SHARED
  jni_bridge.cpp
  ai/ai_host.cpp
  apk/apk_jni.cpp
  game/frame_hook.cpp
  game/game_mode.cpp
  platform/platform_bridge.cpp
  render/zoom_pass.cpp
  ui/hud_view.cpp
  ui/imgui_platform.cpp
  ui/menu_view.cpp
  demo/demo_jni.cpp
  demo/demo_modules.cpp)
target_include_directories(lumen PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(lumen PRIVATE lumen_core lumen_imgui GLESv3 EGL android log)
target_compile_definitions(lumen PRIVATE LUMEN_VERSION="${LUMEN_VERSION}")
# Only JNI_OnLoad is exported; this library lives inside the game's process,
# so nothing else may leak into its symbol namespace.
target_compile_options(lumen PRIVATE -Wall -Wextra -Wpedantic -fvisibility=hidden -fvisibility-inlines-hidden)
target_link_options(lumen PRIVATE -Wl,--gc-sections -Wl,--exclude-libs,ALL)
