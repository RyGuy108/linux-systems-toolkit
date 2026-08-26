#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace kvstore::detail {

std::uint32_t crc32(std::span<const std::byte> bytes);

}  // namespace kvstore::detail
