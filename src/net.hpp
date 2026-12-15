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

/** Downloads `<core_file>.zip` from the libretro buildbot and unpacks the core into `dir`. */
bool download_core(const std::string& core_file, const std::filesystem::path& dir, std::string& error,
                   std::atomic<float>* progress = nullptr);

}  // namespace op
