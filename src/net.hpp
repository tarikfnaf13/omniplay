// HTTPS downloads (libretro buildbot cores, GitHub release check). Windows uses WinHTTP; Android ships its
// cores inside the APK, so there it is not available.
#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace op {

/** Downloads a URL (redirects followed). `progress` (0..1) is updated when the size is known. */
bool http_get(const std::string& url, std::vector<uint8_t>& out, std::string& error,
              std::atomic<float>* progress = nullptr);

/** Address of a core's zip on the libretro buildbot for this platform (nightly builds). */
std::string buildbot_url(const std::string& core_file);

/** Downloads a core's support files (e.g. the PPSSPP font/firmware pack) from the buildbot's assets/system
    folder and unpacks them under `system_dir`. `pack` is the zip name: "PPSSPP.zip". */
bool download_system_files(const std::string& pack, const std::filesystem::path& system_dir, std::string& error,
                           std::atomic<float>* progress = nullptr);

/** Installs the newest RPCS3 (PS3 emulator) build from its official GitHub releases into `dir`: the Windows
    .7z is checked against its published SHA-256 and unpacked with the system's tar, Linux gets the AppImage.
    `exe` receives the program to start. Not available on macOS / Android. */
/** Installs the Wii U / Xbox / Xbox 360 emulator ("WIIU" -> Cemu, "XBOX" -> xemu, "X360" -> Xenia Canary) from its official GitHub release. */
bool download_emulator(const std::string& system_code, const std::filesystem::path& dir, std::filesystem::path& exe,
                       std::string& error, std::atomic<float>* progress = nullptr);

bool download_rpcs3(const std::filesystem::path& dir, std::filesystem::path& exe, std::string& error,
                    std::atomic<float>* progress = nullptr);

/** Downloads `<core_file>.zip` from the libretro buildbot and unpacks the core into `dir`. */
bool download_core(const std::string& core_file, const std::filesystem::path& dir, std::string& error,
                   std::atomic<float>* progress = nullptr);

}  // namespace op
