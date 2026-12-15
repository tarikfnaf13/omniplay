# OmniPlay Native — C++20 front end for libretro cores (SDL3 + OpenGL 3.3 / OpenGL ES 3.0 + Dear ImGui).
# Windows: build.cmd (cmake --preset windows-release).  Android: android/ (Gradle builds this file with the NDK).
cmake_minimum_required(VERSION 3.24)
project(OmniPlayNative VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT ANDROID)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endif()

include(cmake/deps.cmake)

# Platform-independent logic (library, systems, pixels, config, libretro host): also linked by the tests.
add_library(omniplay_core STATIC
  src/systems.cpp
  src/library.cpp
  src/pixels.cpp
  src/store.cpp
  src/retro_core.cpp
  src/menu_model.cpp
  src/patch.cpp
  src/cheats.cpp
  src/input_map.cpp
  src/zip.cpp
  src/touch_pad.cpp
)
target_include_directories(omniplay_core PUBLIC src third_party/libretro)
target_link_libraries(omniplay_core PUBLIC SDL3::SDL3 nlohmann_json::nlohmann_json PRIVATE miniz)
target_compile_definitions(omniplay_core PUBLIC OMNIPLAY_VERSION="${PROJECT_VERSION}")
if(MSVC)
  target_compile_options(omniplay_core PUBLIC /W4 /utf-8 /permissive- /wd4100)
  target_compile_definitions(omniplay_core PUBLIC _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(omniplay_core PUBLIC -Wall -Wextra -Wno-unused-parameter)
endif()

set(OMNIPLAY_APP_SOURCES
  src/main.cpp
  src/app.cpp
  src/gl.cpp
  src/ui.cpp
  src/image.cpp
  src/net.cpp
  src/screens.cpp
  src/android_bridge.cpp
)

if(ANDROID)
  # Android: SDLActivity (Java) + MainActivity (Kotlin) load libomniplay.so and call its SDL_main.
  add_library(omniplay SHARED ${OMNIPLAY_APP_SOURCES})
  target_link_libraries(omniplay PRIVATE omniplay_core imgui stb GLESv3 EGL log android)
  target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES3)
else()
  add_executable(OmniPlayNative WIN32 ${OMNIPLAY_APP_SOURCES} src/omniplay.rc)
  find_package(OpenGL REQUIRED)
  target_link_libraries(OmniPlayNative PRIVATE omniplay_core imgui stb OpenGL::GL)
  if(WIN32)
    target_link_libraries(OmniPlayNative PRIVATE winhttp)
  endif()
  # Assets (fonts, wallpaper, logo, GLSL shaders) are copied next to the executable.
  add_custom_command(TARGET OmniPlayNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:OmniPlayNative>/assets
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:OmniPlayNative>)

  enable_testing()
  add_executable(omniplay_tests tests/test_main.cpp)
  target_link_libraries(omniplay_tests PRIVATE omniplay_core)
  target_compile_definitions(omniplay_tests PRIVATE OMNIPLAY_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  add_custom_command(TARGET omniplay_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:omniplay_tests>)
  add_test(NAME unit COMMAND omniplay_tests)
endif()
