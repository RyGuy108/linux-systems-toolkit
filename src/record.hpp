#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kvstore::detail {

enum class Operation : std::uint8_t {
  put = 1,
  erase = 2,
};

struct DecodedHeader {
  Operation operation{};
  std::uint32_t key_size{};
  std::uint32_t value_size{};
  std::uint32_t checksum{};
};

inline constexpr std::size_t record_header_size = 20;

std::vector<std::byte> encode_record(Operation operation,
                                     std::string_view key,
                                     std::string_view value);
DecodedHeader decode_header(std::span<const std::byte> header);
bool checksum_matches(const DecodedHeader& header,
                      std::span<const std::byte> raw_header,
                      std::span<const std::byte> payload);
std::string bytes_to_string(std::span<const std::byte> bytes);

}  // namespace kvstore::detail
