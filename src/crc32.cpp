#include "crc32.hpp"

#include <array>

namespace kvstore::detail {
namespace {

constexpr std::array<std::uint32_t, 256> make_table() {
  std::array<std::uint32_t, 256> table{};
  for (std::uint32_t index = 0; index < table.size(); ++index) {
    std::uint32_t value = index;
    for (int bit = 0; bit < 8; ++bit) {
      value = (value & 1U) != 0U ? (value >> 1U) ^ 0xEDB88320U
                                : value >> 1U;
    }
    table[index] = value;
  }
  return table;
}

constexpr auto crc_table = make_table();

}  // namespace

std::uint32_t crc32(std::span<const std::byte> bytes) {
  std::uint32_t checksum = 0xFFFFFFFFU;
  for (const std::byte byte : bytes) {
    const auto table_index =
        static_cast<std::uint8_t>(checksum ^ std::to_integer<std::uint8_t>(byte));
    checksum = crc_table[table_index] ^ (checksum >> 8U);
  }
  return checksum ^ 0xFFFFFFFFU;
}

}  // namespace kvstore::detail
