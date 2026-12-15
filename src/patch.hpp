// IPS patches (Turkish fan translations): applied in memory, the ROM file on disk is never changed.
#pragma once
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace op {

/** Applies an IPS patch in place, growing the data when a record writes past the end.
    Returns the number of records applied; throws std::invalid_argument for a file that is not IPS. */
int apply_ips(std::vector<uint8_t>& data, const std::vector<uint8_t>& patch);

}  // namespace op
