# OmniPlay Native — C++20 front end for libretro cores (SDL3 + OpenGL 3.3 / OpenGL ES 3.0 + Dear ImGui).
# Windows: build.cmd (cmake --preset windows-release).  Android: android/ (Gradle builds this file with the NDK).
cmake_minimum_required(VERSION 3.24)
project(OmniPlayNative VERSION 1.2.5 LANGUAGES C CXX)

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
  src/send_server.cpp
  src/sha256.cpp
  src/discord.cpp
)
target_include_directories(omniplay_core PUBLIC src third_party/libretro)
target_link_libraries(omniplay_core PUBLIC SDL3::SDL3 nlohmann_json::nlohmann_json qrcodegen PRIVATE miniz)
if(WIN32)
  target_link_libraries(omniplay_core PUBLIC ws2_32 iphlpapi)
endif()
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

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  # iOS: one app bundle (OpenGL ES 2.0 path shared with Android). The libretro cores cannot be downloaded on iOS, they are bundled:
  # put the iOS builds of the cores (tools/ios-cores.sh fetches them) in ios-cores/ and they are copied into <app>/Frameworks.
  # Files appear in the Files app (UIFileSharingEnabled): games go into OmniPlay/games.
  add_executable(OmniPlayNative MACOSX_BUNDLE ${OMNIPLAY_APP_SOURCES})
  target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES2)
  target_link_libraries(OmniPlayNative PRIVATE omniplay_core imgui stb
    "-framework OpenGLES" "-framework UIKit" "-framework Foundation" "-framework QuartzCore")
  set_target_properties(OmniPlayNative PROPERTIES OUTPUT_NAME OmniPlay
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/ios/Info.plist.in
    MACOSX_BUNDLE_BUNDLE_NAME OmniPlay MACOSX_BUNDLE_GUI_IDENTIFIER com.tarikfnaf13.omniplay
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION} MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2" XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "15.0")
  add_custom_command(TARGET OmniPlayNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets $<TARGET_BUNDLE_DIR:OmniPlayNative>/assets)
  if(EXISTS ${CMAKE_SOURCE_DIR}/ios-cores)
    add_custom_command(TARGET OmniPlayNative POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/ios-cores $<TARGET_BUNDLE_DIR:OmniPlayNative>/Frameworks)
  endif()
  return()
endif()
if(ANDROID)
  # Android: SDLActivity (Java) + MainActivity (Kotlin) load libomniplay.so and call its SDL_main.
  add_library(omniplay SHARED ${OMNIPLAY_APP_SOURCES})
  target_link_libraries(omniplay PRIVATE omniplay_core imgui stb GLESv2 EGL log android)
  target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES2)  # ES 2.0 runs everywhere, also on Mali-450 TV sticks
else()
  add_executable(OmniPlayNative WIN32 ${OMNIPLAY_APP_SOURCES} src/omniplay.rc)
  find_package(OpenGL REQUIRED)
  target_link_libraries(OmniPlayNative PRIVATE omniplay_core imgui stb OpenGL::GL)
  if(WIN32)
    target_link_libraries(OmniPlayNative PRIVATE winhttp)
  else()
    find_package(CURL REQUIRED)  # core downloads on Linux and macOS
    target_link_libraries(OmniPlayNative PRIVATE CURL::libcurl)
  endif()
  if(APPLE)
    # OmniPlay.app: assets in Contents/Resources (SDL_GetBasePath points there), SDL3 next to the binary.
    set_target_properties(OmniPlayNative PROPERTIES MACOSX_BUNDLE TRUE OUTPUT_NAME OmniPlay
      MACOSX_BUNDLE_BUNDLE_NAME OmniPlay MACOSX_BUNDLE_GUI_IDENTIFIER com.tarikfnaf13.omniplay
      MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION} MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
      MACOSX_BUNDLE_ICON_FILE omniplay.icns INSTALL_RPATH "@executable_path/../Frameworks"
      BUILD_WITH_INSTALL_RPATH TRUE)
  elseif(UNIX)
    set_target_properties(OmniPlayNative PROPERTIES INSTALL_RPATH "$ORIGIN" BUILD_WITH_INSTALL_RPATH TRUE)
  endif()
  # Assets (fonts, wallpaper, logo, GLSL shaders) are copied next to the executable (into Resources on macOS).
  if(APPLE)
    add_custom_command(TARGET OmniPlayNative POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets $<TARGET_BUNDLE_CONTENT_DIR:OmniPlayNative>/Resources/assets
      COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_BUNDLE_CONTENT_DIR:OmniPlayNative>/Frameworks
      COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_SONAME_FILE:SDL3::SDL3> $<TARGET_BUNDLE_CONTENT_DIR:OmniPlayNative>/Frameworks)
  else()
    # Windows: SDL3.dll; Linux: libSDL3.so.0 (the name the program asks for, found through $ORIGIN).
    add_custom_command(TARGET OmniPlayNative POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:OmniPlayNative>/assets
      COMMAND ${CMAKE_COMMAND} -E copy_if_different $<IF:$<BOOL:${WIN32}>,$<TARGET_FILE:SDL3::SDL3>,$<TARGET_SONAME_FILE:SDL3::SDL3>> $<TARGET_FILE_DIR:OmniPlayNative>)
  endif()

  enable_testing()
  add_executable(omniplay_tests tests/test_main.cpp)
  target_link_libraries(omniplay_tests PRIVATE omniplay_core)
  target_compile_definitions(omniplay_tests PRIVATE OMNIPLAY_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  add_custom_command(TARGET omniplay_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:omniplay_tests>)
  add_test(NAME unit COMMAND omniplay_tests)
endif()
