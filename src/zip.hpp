// Reading one file out of a .zip held in memory (cores from the libretro buildbot come zipped).
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace op {

/** Extracts every file of the zip bytes under `dir` (entries that would land outside it are skipped). */
bool unzip_all(const std::vector<uint8_t>& zip, const std::filesystem::path& dir, std::string& error);

/** Extracts `name` from the zip bytes into `out`. Returns false when the zip is broken or has no such file. */
bool unzip_file(const std::vector<uint8_t>& zip, const std::string& name, std::vector<uint8_t>& out);

}  // namespace op
