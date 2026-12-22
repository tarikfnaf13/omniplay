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
  // OmniPlayNative --download-rpcs3 <folder>: install RPCS3 there and exit (checks the installer; does not run RPCS3).
  if (argc == 3 && std::string(argv[1]) == "--download-rpcs3") {
    std::string err;
    std::filesystem::path exe;
    bool ok = op::download_rpcs3(op::path_from_utf8(argv[2]), exe, err);
    SDL_Log("%s", ok ? ("rpcs3 ready: " + op::path_to_utf8(exe)).c_str() : ("rpcs3 failed: " + err).c_str());
    return ok ? 0 : 1;
  }
  // OmniPlayNative --download-emulator <WIIU|XBOX|X360> <folder>: install that console's emulator and exit (does not run it).
  if (argc == 4 && std::string(argv[1]) == "--download-emulator") {
    std::string err;
    std::filesystem::path exe;
    bool ok = op::download_emulator(argv[2], op::path_from_utf8(argv[3]), exe, err);
    SDL_Log("%s", ok ? ("emulator ready: " + op::path_to_utf8(exe)).c_str() : ("emulator failed: " + err).c_str());
    return ok ? 0 : 1;
  }
  op::App app(op::parse_options(argc, argv));
  return app.run();
}
