#include "zip.hpp"

#include <miniz.h>

#include <fstream>

#include "utf8.hpp"

namespace op {

bool unzip_all(const std::vector<uint8_t>& zip, const std::filesystem::path& dir, std::string& error) {
  namespace fs = std::filesystem;
  mz_zip_archive a{};
  if (zip.empty() || !mz_zip_reader_init_mem(&a, zip.data(), zip.size(), 0)) {
    error = "Zip dosyası bozuk";
    return false;
  }
  bool ok = true;
  for (mz_uint i = 0; ok && i < mz_zip_reader_get_num_files(&a); ++i) {
    mz_zip_archive_file_stat st{};
    if (!mz_zip_reader_file_stat(&a, i, &st)) continue;
    std::string name = st.m_filename;
    // Never write outside `dir` (no absolute paths, drive letters or "..").
    if (name.empty() || name[0] == '/' || name[0] == '\\' || name.find(':') != std::string::npos ||
        name.find("..") != std::string::npos) {
      continue;
    }
    fs::path out = dir / path_from_utf8(name);
    std::error_code ec;
    if (mz_zip_reader_is_file_a_directory(&a, i)) {
      fs::create_directories(out, ec);
      continue;
    }
    fs::create_directories(out.parent_path(), ec);
    size_t size = 0;
    void* p = mz_zip_reader_extract_to_heap(&a, i, &size, 0);
    if (!p) {
      error = "Zip'ten çıkarılamadı: " + name;
      ok = false;
      break;
    }
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    f.write(static_cast<const char*>(p), static_cast<std::streamsize>(size));
    mz_free(p);
    if (!f) {
      error = "Yazılamadı: " + name;
      ok = false;
    }
  }
  mz_zip_reader_end(&a);
  return ok;
}

bool unzip_file(const std::vector<uint8_t>& zip, const std::string& name, std::vector<uint8_t>& out) {
  mz_zip_archive a{};
  if (zip.empty() || !mz_zip_reader_init_mem(&a, zip.data(), zip.size(), 0)) return false;
  size_t size = 0;
  void* p = mz_zip_reader_extract_file_to_heap(&a, name.c_str(), &size, 0);
  bool ok = p != nullptr;
  if (ok) {
    auto* b = static_cast<uint8_t*>(p);
    out.assign(b, b + size);
    mz_free(p);
  }
  mz_zip_reader_end(&a);
  return ok;
}

}  // namespace op
