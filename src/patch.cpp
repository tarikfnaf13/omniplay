#include "patch.hpp"

#include <algorithm>
#include <cstring>

namespace op {

int apply_ips(std::vector<uint8_t>& data, const std::vector<uint8_t>& patch) {
  if (patch.size() < 5 || std::memcmp(patch.data(), "PATCH", 5) != 0) throw std::invalid_argument("Geçersiz IPS dosyası");
  size_t i = 5;
  int n = 0;
  auto be = [&](size_t at, int bytes) {
    size_t v = 0;
    for (int k = 0; k < bytes; ++k) v = (v << 8) | patch[at + k];
    return v;
  };
  while (i + 3 <= patch.size()) {
    if (std::memcmp(patch.data() + i, "EOF", 3) == 0) break;
    if (i + 5 > patch.size()) throw std::invalid_argument("IPS dosyası yarım kalmış");
    size_t off = be(i, 3), size = be(i + 3, 2);
    i += 5;
    if (size == 0) {  // RLE record: <count:2> <byte>
      if (i + 3 > patch.size()) throw std::invalid_argument("IPS dosyası yarım kalmış");
      size_t run = be(i, 2);
      uint8_t value = patch[i + 2];
      i += 3;
      if (data.size() < off + run) data.resize(off + run);
      std::fill_n(data.begin() + static_cast<long>(off), run, value);
    } else {
      if (i + size > patch.size()) throw std::invalid_argument("IPS dosyası yarım kalmış");
      if (data.size() < off + size) data.resize(off + size);
      std::copy_n(patch.begin() + static_cast<long>(i), size, data.begin() + static_cast<long>(off));
      i += size;
    }
    ++n;
  }
  return n;
}

}  // namespace op
