#include "crc32.hpp"
#include "kvstore/store.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

namespace {

void check(bool condition, std::string_view message) {
  if (!condition) {
    throw std::runtime_error(std::string(message));
  }
}

class TemporaryDirectory {
 public:
  TemporaryDirectory() {
    std::string path_template =
        (std::filesystem::temp_directory_path() / "kvstore-test-XXXXXX").string();
    std::vector<char> writable(path_template.begin(), path_template.end());
    writable.push_back('\0');
    const char* result = ::mkdtemp(writable.data());
    if (result == nullptr) {
      throw std::runtime_error("could not create test directory");
    }
    path_ = result;
  }

  ~TemporaryDirectory() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
  }

  TemporaryDirectory(const TemporaryDirectory&) = delete;
  TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

  [[nodiscard]] std::filesystem::path database() const {
    return path_ / "test.db";
  }

 private:
  std::filesystem::path path_;
};

void append_bytes(const std::filesystem::path& path,
                  std::span<const std::byte> bytes) {
  const int descriptor = ::open(path.c_str(), O_WRONLY | O_APPEND);
  if (descriptor < 0) {
    throw std::runtime_error("could not open test database for appending");
  }
  const ssize_t written = ::write(descriptor, bytes.data(), bytes.size());
  ::close(descriptor);
  if (written != static_cast<ssize_t>(bytes.size())) {
    throw std::runtime_error("could not append test bytes");
  }
}

void flip_byte(const std::filesystem::path& path, std::uint64_t offset) {
  std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
  if (!file) {
    throw std::runtime_error("could not open test database for corruption");
  }
  file.seekg(static_cast<std::streamoff>(offset));
  char byte = 0;
  file.read(&byte, 1);
  check(file.good(), "could not read byte to corrupt");
  byte ^= 0x5A;
  file.seekp(static_cast<std::streamoff>(offset));
  file.write(&byte, 1);
  check(file.good(), "could not write corrupted byte");
}

void test_crc32_reference_value() {
  constexpr std::string_view input = "123456789";
  const auto characters =
      std::span<const char>(input.data(), input.size());
  check(kvstore::detail::crc32(std::as_bytes(characters)) == 0xCBF43926U,
        "CRC-32 reference vector did not match");
}

void test_put_get_delete_and_restart() {
  TemporaryDirectory directory;
  const auto path = directory.database();

  {
    kvstore::Store store(path, kvstore::AccessMode::read_write);
    store.put("username", "ryan");
    store.put("language", "cpp");
    store.put("username", "ryan_shankar");
    store.put("empty", "");
    store.put("binary", std::string("a\0b", 3));
    check(store.get("username") == "ryan_shankar", "overwrite failed");
    check(store.get("empty") == "", "empty value failed");
    check(store.get("binary") == std::string("a\0b", 3),
          "binary value failed");
    check(store.stats().entry_count == 4, "entry count was incorrect");
    check(store.stats().record_count == 5, "record count was incorrect");
  }

  {
    kvstore::Store store(path);
    check(store.get("username") == "ryan_shankar",
          "value did not survive restart");
    check(store.get("language") == "cpp", "second value was not recovered");
    check(store.entries().size() == 4, "list state was not recovered");
  }

  {
    kvstore::Store store(path, kvstore::AccessMode::read_write);
    check(store.erase("username"), "existing key was not deleted");
    check(!store.erase("missing"), "missing delete should return false");
  }

  kvstore::Store final_store(path);
  check(!final_store.get("username").has_value(),
        "deleted key returned after restart");
  check(final_store.get("language") == "cpp",
        "unrelated value was lost during delete");
}

void test_validation() {
  TemporaryDirectory directory;
  kvstore::Store store(directory.database(), kvstore::AccessMode::read_write);

  bool rejected_empty_key = false;
  try {
    store.put("", "value");
  } catch (const std::invalid_argument&) {
    rejected_empty_key = true;
  }
  check(rejected_empty_key, "empty key should be rejected");

  bool rejected_large_key = false;
  try {
    store.put(std::string(kvstore::Store::max_key_bytes + 1, 'k'), "value");
  } catch (const std::invalid_argument&) {
    rejected_large_key = true;
  }
  check(rejected_large_key, "oversized key should be rejected");
}

void test_compaction() {
  TemporaryDirectory directory;
  const auto path = directory.database();

  std::uint64_t before = 0;
  std::uint64_t after = 0;
  {
    kvstore::Store store(path, kvstore::AccessMode::read_write);
    for (int version = 0; version < 60; ++version) {
      store.put("frequently-updated", "value-" + std::to_string(version));
    }
    store.put("temporary", "remove me");
    check(store.erase("temporary"), "compaction setup delete failed");
    before = store.stats().file_bytes;
    store.compact();
    after = store.stats().file_bytes;
    check(store.stats().record_count == 1,
          "compaction should leave one live record");
  }

  check(after < before, "compaction did not reduce the database size");
  kvstore::Store reopened(path);
  check(reopened.get("frequently-updated") == "value-59",
        "compaction changed the live value");
  check(!reopened.get("temporary").has_value(),
        "compaction resurrected a deleted value");
}

void test_partial_tail_recovery() {
  TemporaryDirectory directory;
  const auto path = directory.database();
  {
    kvstore::Store store(path, kvstore::AccessMode::read_write);
    store.put("stable", "value");
  }
  const auto valid_size = std::filesystem::file_size(path);
  const std::array<std::byte, 7> partial{
      std::byte{'K'}, std::byte{'V'}, std::byte{'S'}, std::byte{'1'},
      std::byte{1},   std::byte{1},   std::byte{0}};
  append_bytes(path, partial);

  {
    kvstore::Store reader(path);
    check(reader.get("stable") == "value",
          "reader did not recover the valid prefix");
    check(reader.stats().recovered_tail_bytes == partial.size(),
          "reader did not report the partial tail");
    check(std::filesystem::file_size(path) == valid_size + partial.size(),
          "read-only recovery modified the file");
  }

  {
    kvstore::Store writer(path, kvstore::AccessMode::read_write);
    check(writer.get("stable") == "value",
          "writer did not recover the valid prefix");
    check(writer.stats().recovered_tail_bytes == partial.size(),
          "writer did not report recovered bytes");
  }
  check(std::filesystem::file_size(path) == valid_size,
        "writable recovery did not truncate the partial tail");
}

void test_bad_final_checksum_is_recovered() {
  TemporaryDirectory directory;
  const auto path = directory.database();
  std::uint64_t first_record_size = 0;
  {
    kvstore::Store store(path, kvstore::AccessMode::read_write);
    store.put("stable", "one");
    first_record_size = store.stats().file_bytes;
    store.put("doomed", "two");
  }
  const auto full_size = std::filesystem::file_size(path);
  flip_byte(path, full_size - 1);

  {
    kvstore::Store store(path, kvstore::AccessMode::read_write);
    check(store.get("stable") == "one", "valid record was lost");
    check(!store.get("doomed").has_value(),
          "record with a bad final checksum was applied");
    check(store.stats().recovered_tail_bytes == full_size - first_record_size,
          "bad final record recovery size was incorrect");
  }
  check(std::filesystem::file_size(path) == first_record_size,
        "bad final record was not removed");
}

void test_middle_corruption_is_rejected() {
  TemporaryDirectory directory;
  const auto path = directory.database();
  {
    kvstore::Store store(path, kvstore::AccessMode::read_write);
    store.put("first", "one");
    store.put("second", "two");
  }
  flip_byte(path, 20);

  bool rejected = false;
  try {
    kvstore::Store store(path);
  } catch (const std::runtime_error&) {
    rejected = true;
  }
  check(rejected, "corruption before the final record should be rejected");
}

}  // namespace

int main() {
  const std::vector<std::pair<std::string, std::function<void()>>> tests{
      {"crc32 reference", test_crc32_reference_value},
      {"put/get/delete/restart", test_put_get_delete_and_restart},
      {"validation", test_validation},
      {"compaction", test_compaction},
      {"partial tail recovery", test_partial_tail_recovery},
      {"final checksum recovery", test_bad_final_checksum_is_recovered},
      {"middle corruption rejection", test_middle_corruption_is_rejected},
  };

  std::size_t failures = 0;
  for (const auto& [name, test] : tests) {
    try {
      test();
      std::cout << "PASS: " << name << '\n';
    } catch (const std::exception& error) {
      ++failures;
      std::cerr << "FAIL: " << name << ": " << error.what() << '\n';
    }
  }

  if (failures != 0) {
    std::cerr << failures << " test(s) failed\n";
    return 1;
  }
  std::cout << tests.size() << " tests passed\n";
  return 0;
}
