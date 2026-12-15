// OmniPlay Native entry point. SDL3 provides the platform main (WinMain on Windows, SDL_main on Android).
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <string>

#include "app.hpp"
#include "net.hpp"
#include "utf8.hpp"

int main(int argc, char** argv) {
  // OmniPlayNative --download-core snes9x_libretro.dll <folder>: fetch one core and exit (used to check the downloader).
  if (argc == 4 && std::string(argv[1]) == "--download-core") {
    std::string err;
    bool ok = op::download_core(argv[2], op::path_from_utf8(argv[3]), err);
    if (!ok) SDL_Log("download failed: %s", err.c_str());
    return ok ? 0 : 1;
  }
  op::App app(op::parse_options(argc, argv));
  return app.run();
}
