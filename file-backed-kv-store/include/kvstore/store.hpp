#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace kvstore {

enum class AccessMode {
  read_only,
  read_write,
};

struct StoreStats {
  std::size_t entry_count{};
  std::uint64_t record_count{};
  std::uint64_t file_bytes{};
  std::uint64_t live_payload_bytes{};
  std::uint64_t recovered_tail_bytes{};
};

class Store {
 public:
  explicit Store(std::filesystem::path path,
                 AccessMode mode = AccessMode::read_only);
  ~Store();

  Store(const Store&) = delete;
  Store& operator=(const Store&) = delete;
  Store(Store&&) = delete;
  Store& operator=(Store&&) = delete;

  void put(std::string key, std::string value);
  [[nodiscard]] std::optional<std::string> get(
      std::string_view key) const;
  bool erase(std::string_view key);
  [[nodiscard]] const std::map<std::string, std::string>& entries() const;
  [[nodiscard]] StoreStats stats() const;
  void compact();

  static constexpr std::size_t max_key_bytes = 1024U * 1024U;
  static constexpr std::size_t max_value_bytes = 64U * 1024U * 1024U;

 private:
  std::filesystem::path path_;
  std::filesystem::path lock_path_;
  AccessMode mode_;
  int lock_fd_{-1};
  int data_fd_{-1};
  std::map<std::string, std::string> entries_;
  StoreStats stats_;

  void require_writable() const;
  void open_and_lock();
  void open_data_file();
  void load();
  void append_put(std::string_view key, std::string_view value);
  void append_delete(std::string_view key);
  void replace_with_compacted_file();
};

}  // namespace kvstore
