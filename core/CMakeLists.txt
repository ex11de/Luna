# SPDX-License-Identifier: AGPL-3.0-only
cmake_minimum_required(VERSION 3.22)
project(lumen_core LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT ANDROID)
  find_package(ZLIB REQUIRED)  # the APK repacker needs inflate/deflate and crc32
endif()

add_library(lumen_core STATIC
  src/ai/ai_settings.cpp
  src/ai/plan.cpp
  src/ai/provider.cpp
  src/ai/secret_store.cpp
  src/ai/session.cpp
  src/ai/system_prompt.cpp
  src/ai/tools.cpp
  src/bind_engine.cpp
  src/binds.cpp
  src/client.cpp
  src/config.cpp
  src/fps_counter.cpp
  src/fs_util.cpp
  src/input.cpp
  src/json.cpp
  src/log.cpp
  src/module.cpp
  src/module_manager.cpp
  src/setting.cpp
  src/apk/axml.cpp
  src/apk/patcher.cpp
  src/apk/sha256.cpp
  src/apk/sign.cpp
  src/apk/zip.cpp
  src/modules/fps_hud.cpp
  src/modules/zoom.cpp
  src/hook/got_hook.cpp
  src/hook/rtti.cpp
  src/pack/checksum.cpp
  src/pack/pack_builder.cpp
  src/pack/pack_install.cpp
  src/pack/png.cpp
  src/pack/slots.cpp
  src/pack/uuid.cpp
  src/pack/zip_writer.cpp
  src/ui/anim.cpp
  src/ui/color_math.cpp
  src/ui/layout.cpp
  src/ui/measure.cpp
  src/ui/menu_module.cpp
  src/ui/menu_state.cpp
  src/ui/scroll.cpp
  src/ui/theme.cpp)
target_include_directories(lumen_core PUBLIC include)
if(ANDROID)
  target_link_libraries(lumen_core PUBLIC z)  # zlib is part of the NDK sysroot
else()
  target_link_libraries(lumen_core PUBLIC ZLIB::ZLIB)
endif()
set_target_properties(lumen_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(lumen_core PRIVATE -Wall -Wextra -Wpedantic)

# Host unit tests: cmake -S core -B build/host && cmake --build build/host && ctest --test-dir build/host
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  option(LUMEN_BUILD_TESTS "Build the core unit tests" ON)
else()
  option(LUMEN_BUILD_TESTS "Build the core unit tests" OFF)
endif()

if(LUMEN_BUILD_TESTS)
  enable_testing()
  add_executable(core_tests tests/core_tests.cpp tests/ui_tests.cpp tests/pack_tests.cpp tests/ai_tests.cpp tests/hook_tests.cpp tests/module_tests.cpp tests/apk_tests.cpp ../app/src/main/cpp/demo/demo_modules.cpp)
  target_include_directories(core_tests PRIVATE ../app/src/main/cpp)
  target_link_libraries(core_tests PRIVATE lumen_core)
  target_compile_options(core_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME core_tests COMMAND core_tests)
endif()
