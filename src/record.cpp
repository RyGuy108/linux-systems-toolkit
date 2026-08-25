#include "record.hpp"

#include "crc32.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>

namespace kvstore::detail {
namespace {

constexpr std::array<std::byte, 4> magic{
    std::byte{'K'}, std::byte{'V'}, std::byte{'S'}, std::byte{'1'}};
constexpr std::uint8_t format_version = 1;

void append_u32(std::vector<std::byte>& output, std::uint32_t value) {
  for (unsigned int shift = 0; shift < 32; shift += 8) {
    output.push_back(static_cast<std::byte>((value >> shift) & 0xFFU));
  }
}

std::uint32_t read_u32(std::span<const std::byte> bytes) {
  std::uint32_t value = 0;
  for (unsigned int shift = 0; shift < 32; shift += 8) {
    value |= static_cast<std::uint32_t>(
                 std::to_integer<std::uint8_t>(bytes[shift / 8]))
             << shift;
  }
  return value;
}

void append_string(std::vector<std::byte>& output, std::string_view value) {
  for (const char character : value) {
    output.push_back(
        static_cast<std::byte>(static_cast<unsigned char>(character)));
  }
}

std::vector<std::byte> checksum_input(Operation operation,
                                      std::uint32_t key_size,
                                      std::uint32_t value_size,
                                      std::span<const std::byte> payload) {
  std::vector<std::byte> input;
  input.reserve(12 + payload.size());
  input.push_back(static_cast<std::byte>(format_version));
  input.push_back(static_cast<std::byte>(operation));
  input.push_back(std::byte{0});
  input.push_back(std::byte{0});
  append_u32(input, key_size);
  append_u32(input, value_size);
  input.insert(input.end(), payload.begin(), payload.end());
  return input;
}

}  // namespace

std::vector<std::byte> encode_record(Operation operation,
                                     std::string_view key,
                                     std::string_view value) {
  if (key.size() > std::numeric_limits<std::uint32_t>::max() ||
      value.size() > std::numeric_limits<std::uint32_t>::max()) {
    throw std::invalid_argument("record is too large");
  }

  const auto key_size = static_cast<std::uint32_t>(key.size());
  const auto value_size = static_cast<std::uint32_t>(value.size());

  std::vector<std::byte> payload;
  payload.reserve(key.size() + value.size());
  append_string(payload, key);
  append_string(payload, value);

  const auto checksum_bytes =
      checksum_input(operation, key_size, value_size, payload);

  std::vector<std::byte> record;
  record.reserve(record_header_size + payload.size());
  record.insert(record.end(), magic.begin(), magic.end());
  record.push_back(static_cast<std::byte>(format_version));
  record.push_back(static_cast<std::byte>(operation));
  record.push_back(std::byte{0});
  record.push_back(std::byte{0});
  append_u32(record, key_size);
  append_u32(record, value_size);
  append_u32(record, crc32(checksum_bytes));
  record.insert(record.end(), payload.begin(), payload.end());
  return record;
}

DecodedHeader decode_header(std::span<const std::byte> header) {
  if (header.size() != record_header_size) {
    throw std::runtime_error("invalid record header size");
  }
  if (!std::equal(magic.begin(), magic.end(), header.begin())) {
    throw std::runtime_error("invalid record magic");
  }
  if (std::to_integer<std::uint8_t>(header[4]) != format_version) {
    throw std::runtime_error("unsupported record version");
  }
  if (header[6] != std::byte{0} || header[7] != std::byte{0}) {
    throw std::runtime_error("invalid reserved record bytes");
  }

  const auto raw_operation = std::to_integer<std::uint8_t>(header[5]);
  if (raw_operation != static_cast<std::uint8_t>(Operation::put) &&
      raw_operation != static_cast<std::uint8_t>(Operation::erase)) {
    throw std::runtime_error("invalid record operation");
  }

  DecodedHeader decoded;
  decoded.operation = static_cast<Operation>(raw_operation);
  decoded.key_size = read_u32(header.subspan(8, 4));
  decoded.value_size = read_u32(header.subspan(12, 4));
  decoded.checksum = read_u32(header.subspan(16, 4));
  return decoded;
}

bool checksum_matches(const DecodedHeader& header,
                      std::span<const std::byte> raw_header,
                      std::span<const std::byte> payload) {
  if (raw_header.size() != record_header_size) {
    return false;
  }
  const auto input =
      checksum_input(header.operation, header.key_size, header.value_size, payload);
  return crc32(input) == header.checksum;
}

std::string bytes_to_string(std::span<const std::byte> bytes) {
  std::string result;
  result.reserve(bytes.size());
  for (const std::byte byte : bytes) {
    result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
  }
  return result;
}

}  // namespace kvstore::detail
