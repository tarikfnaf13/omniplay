#include "zip.hpp"

#include <miniz.h>

namespace op {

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
