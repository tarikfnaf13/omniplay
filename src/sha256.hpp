// SHA-256 (FIPS 180-4) for checking downloads against the checksum their publisher lists.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace op {

/** Lower-case hex SHA-256 of `size` bytes. */
std::string sha256_hex(const uint8_t* data, size_t size);

}  // namespace op
