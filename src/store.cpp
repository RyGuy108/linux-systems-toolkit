#include "kvstore/store.hpp"

#include "record.hpp"

#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace kvstore {
namespace {

using detail::Operation;

[[noreturn]] void throw_system_error(const std::string& action) {
  throw std::system_error(errno, std::generic_category(), action);
}

int close_noexcept(int descriptor) {
  if (descriptor < 0) {
    return 0;
  }
  int result = 0;
  do {
    result = ::close(descriptor);
  } while (result < 0 && errno == EINTR);
  return result;
}

std::uint64_t descriptor_size(int descriptor) {
  struct stat information {};
  if (::fstat(descriptor, &information) < 0) {
    throw_system_error("could not inspect database file");
  }
  if (information.st_size < 0) {
    throw std::runtime_error("database file has a negative size");
  }
  return static_cast<std::uint64_t>(information.st_size);
}

void read_exact_at(int descriptor,
                   std::span<std::byte> destination,
                   std::uint64_t offset) {
  std::size_t completed = 0;
  while (completed < destination.size()) {
    const auto request = destination.size() - completed;
    const auto current_offset =
        static_cast<off_t>(offset + static_cast<std::uint64_t>(completed));
    const ssize_t amount =
        ::pread(descriptor, destination.data() + completed, request, current_offset);
    if (amount > 0) {
      completed += static_cast<std::size_t>(amount);
      continue;
    }
    if (amount < 0 && errno == EINTR) {
      continue;
    }
    if (amount == 0) {
      throw std::runtime_error("database changed while it was being read");
    }
    throw_system_error("could not read database file");
  }
}

void write_all(int descriptor, std::span<const std::byte> bytes) {
  std::size_t completed = 0;
  while (completed < bytes.size()) {
    const ssize_t amount =
        ::write(descriptor, bytes.data() + completed, bytes.size() - completed);
    if (amount > 0) {
      completed += static_cast<std::size_t>(amount);
      continue;
    }
    if (amount < 0 && errno == EINTR) {
      continue;
    }
    throw_system_error("could not write database file");
  }
}

void sync_file(int descriptor) {
#if defined(__linux__)
  if (::fdatasync(descriptor) < 0) {
#else
  if (::fsync(descriptor) < 0) {
#endif
    throw_system_error("could not flush database file");
  }
}

void sync_parent_directory(const std::filesystem::path& database_path) {
  auto parent = database_path.parent_path();
  if (parent.empty()) {
    parent = ".";
  }

  int flags = O_RDONLY;
#ifdef O_CLOEXEC
  flags |= O_CLOEXEC;
#endif
#ifdef O_DIRECTORY
  flags |= O_DIRECTORY;
#endif

  const int descriptor = ::open(parent.c_str(), flags);
  if (descriptor < 0) {
    throw_system_error("could not open database directory for syncing");
  }
  if (::fsync(descriptor) < 0) {
    const int saved_errno = errno;
    close_noexcept(descriptor);
    if (saved_errno == EINVAL || saved_errno == ENOTSUP || saved_errno == EBADF) {
      return;
    }
    errno = saved_errno;
    throw_system_error("could not flush database directory");
  }
  close_noexcept(descriptor);
}

std::uint64_t live_payload_size(
    const std::map<std::string, std::string>& entries) {
  std::uint64_t result = 0;
  for (const auto& [key, value] : entries) {
    result += static_cast<std::uint64_t>(key.size());
    result += static_cast<std::uint64_t>(value.size());
  }
  return result;
}

std::string corruption_message(std::uint64_t offset,
                               const std::string& reason) {
  return "corrupt database record at byte " + std::to_string(offset) +
         ": " + reason;
}

}  // namespace

Store::Store(std::filesystem::path path, AccessMode mode)
    : path_(std::move(path)),
      lock_path_(path_.string() + ".lock"),
      mode_(mode) {
  if (path_.empty()) {
    throw std::invalid_argument("database path must not be empty");
  }
  open_and_lock();
  try {
    open_data_file();
    load();
  } catch (...) {
    close_noexcept(data_fd_);
    data_fd_ = -1;
    if (lock_fd_ >= 0) {
      ::flock(lock_fd_, LOCK_UN);
    }
    close_noexcept(lock_fd_);
    lock_fd_ = -1;
    throw;
  }
}

Store::~Store() {
  close_noexcept(data_fd_);
  if (lock_fd_ >= 0) {
    ::flock(lock_fd_, LOCK_UN);
  }
  close_noexcept(lock_fd_);
}

void Store::require_writable() const {
  if (mode_ != AccessMode::read_write) {
    throw std::logic_error("database was opened read-only");
  }
}

void Store::open_and_lock() {
  int flags = O_RDWR | O_CREAT;
#ifdef O_CLOEXEC
  flags |= O_CLOEXEC;
#endif
  lock_fd_ = ::open(lock_path_.c_str(), flags, 0644);
  if (lock_fd_ < 0) {
    throw_system_error("could not open lock file '" + lock_path_.string() + "'");
  }

  const int operation =
      mode_ == AccessMode::read_write ? LOCK_EX : LOCK_SH;
  if (::flock(lock_fd_, operation) < 0) {
    const int saved_errno = errno;
    close_noexcept(lock_fd_);
    lock_fd_ = -1;
    errno = saved_errno;
    throw_system_error("could not lock database '" + path_.string() + "'");
  }
}

void Store::open_data_file() {
  int flags = mode_ == AccessMode::read_write ? O_RDWR | O_CREAT : O_RDONLY;
#ifdef O_CLOEXEC
  flags |= O_CLOEXEC;
#endif
  data_fd_ = ::open(path_.c_str(), flags, 0644);
  if (data_fd_ < 0 && mode_ == AccessMode::read_only && errno == ENOENT) {
    return;
  }
  if (data_fd_ < 0) {
    throw_system_error("could not open database '" + path_.string() + "'");
  }
}

void Store::load() {
  entries_.clear();
  stats_ = {};
  if (data_fd_ < 0) {
    return;
  }

  const std::uint64_t original_size = descriptor_size(data_fd_);
  stats_.file_bytes = original_size;
  std::uint64_t offset = 0;

  while (offset < original_size) {
    const std::uint64_t remaining = original_size - offset;
    if (remaining < detail::record_header_size) {
      break;
    }

    std::vector<std::byte> raw_header(detail::record_header_size);
    read_exact_at(data_fd_, raw_header, offset);

    detail::DecodedHeader header;
    try {
      header = detail::decode_header(raw_header);
    } catch (const std::exception& error) {
      throw std::runtime_error(corruption_message(offset, error.what()));
    }

    if (header.key_size == 0 || header.key_size > max_key_bytes) {
      throw std::runtime_error(
          corruption_message(offset, "invalid key length"));
    }
    if (header.value_size > max_value_bytes) {
      throw std::runtime_error(
          corruption_message(offset, "invalid value length"));
    }
    if (header.operation == Operation::erase && header.value_size != 0) {
      throw std::runtime_error(
          corruption_message(offset, "delete record contains a value"));
    }

    const std::uint64_t payload_size =
        static_cast<std::uint64_t>(header.key_size) + header.value_size;
    const std::uint64_t record_size = detail::record_header_size + payload_size;
    if (record_size > remaining) {
      break;
    }

    std::vector<std::byte> payload(static_cast<std::size_t>(payload_size));
    read_exact_at(data_fd_, payload, offset + detail::record_header_size);
    if (!detail::checksum_matches(header, raw_header, payload)) {
      if (record_size == remaining) {
        break;
      }
      throw std::runtime_error(
          corruption_message(offset, "checksum mismatch"));
    }

    const auto key = detail::bytes_to_string(
        std::span<const std::byte>(payload).first(header.key_size));
    const auto value = detail::bytes_to_string(
        std::span<const std::byte>(payload).subspan(header.key_size));
    if (header.operation == Operation::put) {
      entries_.insert_or_assign(key, value);
    } else {
      entries_.erase(key);
    }

    ++stats_.record_count;
    offset += record_size;
  }

  if (offset != original_size) {
    stats_.recovered_tail_bytes = original_size - offset;
    if (mode_ == AccessMode::read_write) {
      if (::ftruncate(data_fd_, static_cast<off_t>(offset)) < 0) {
        throw_system_error("could not remove incomplete database tail");
      }
      sync_file(data_fd_);
      stats_.file_bytes = offset;
    }
  }

  stats_.entry_count = entries_.size();
  stats_.live_payload_bytes = live_payload_size(entries_);
}

void Store::append_put(std::string_view key, std::string_view value) {
  const auto record = detail::encode_record(Operation::put, key, value);
  const std::uint64_t original_size = descriptor_size(data_fd_);
  if (::lseek(data_fd_, 0, SEEK_END) < 0) {
    throw_system_error("could not seek to the database tail");
  }
  try {
    write_all(data_fd_, record);
    sync_file(data_fd_);
  } catch (...) {
    ::ftruncate(data_fd_, static_cast<off_t>(original_size));
    throw;
  }
  ++stats_.record_count;
  stats_.file_bytes = original_size + record.size();
}

void Store::append_delete(std::string_view key) {
  const auto record = detail::encode_record(Operation::erase, key, {});
  const std::uint64_t original_size = descriptor_size(data_fd_);
  if (::lseek(data_fd_, 0, SEEK_END) < 0) {
    throw_system_error("could not seek to the database tail");
  }
  try {
    write_all(data_fd_, record);
    sync_file(data_fd_);
  } catch (...) {
    ::ftruncate(data_fd_, static_cast<off_t>(original_size));
    throw;
  }
  ++stats_.record_count;
  stats_.file_bytes = original_size + record.size();
}

void Store::put(std::string key, std::string value) {
  require_writable();
  if (key.empty()) {
    throw std::invalid_argument("key must not be empty");
  }
  if (key.size() > max_key_bytes) {
    throw std::invalid_argument("key exceeds the 1 MiB limit");
  }
  if (value.size() > max_value_bytes) {
    throw std::invalid_argument("value exceeds the 64 MiB limit");
  }

  append_put(key, value);
  entries_.insert_or_assign(std::move(key), std::move(value));
  stats_.entry_count = entries_.size();
  stats_.live_payload_bytes = live_payload_size(entries_);
}

std::optional<std::string> Store::get(std::string_view key) const {
  const auto found = entries_.find(std::string(key));
  if (found == entries_.end()) {
    return std::nullopt;
  }
  return found->second;
}

bool Store::erase(std::string_view key) {
  require_writable();
  const auto found = entries_.find(std::string(key));
  if (found == entries_.end()) {
    return false;
  }

  append_delete(key);
  entries_.erase(found);
  stats_.entry_count = entries_.size();
  stats_.live_payload_bytes = live_payload_size(entries_);
  return true;
}

const std::map<std::string, std::string>& Store::entries() const {
  return entries_;
}

StoreStats Store::stats() const {
  return stats_;
}

void Store::compact() {
  require_writable();
  replace_with_compacted_file();
}

void Store::replace_with_compacted_file() {
  std::string template_path = path_.string() + ".compact.XXXXXX";
  std::vector<char> writable_path(template_path.begin(), template_path.end());
  writable_path.push_back('\0');

  int temporary_fd = ::mkstemp(writable_path.data());
  if (temporary_fd < 0) {
    throw_system_error("could not create compaction file");
  }
  const std::filesystem::path temporary_path(writable_path.data());
  bool renamed = false;

  try {
    struct stat information {};
    if (data_fd_ >= 0 && ::fstat(data_fd_, &information) == 0) {
      if (::fchmod(temporary_fd, information.st_mode & 0777) < 0) {
        throw_system_error("could not set compacted database permissions");
      }
    }

    std::uint64_t compacted_size = 0;
    for (const auto& [key, value] : entries_) {
      const auto record = detail::encode_record(Operation::put, key, value);
      write_all(temporary_fd, record);
      compacted_size += record.size();
    }
    sync_file(temporary_fd);
    if (close_noexcept(temporary_fd) < 0) {
      temporary_fd = -1;
      throw_system_error("could not close compacted database");
    }
    temporary_fd = -1;

    if (::rename(temporary_path.c_str(), path_.c_str()) < 0) {
      throw_system_error("could not replace database after compaction");
    }
    renamed = true;
    sync_parent_directory(path_);

    close_noexcept(data_fd_);
    data_fd_ = ::open(path_.c_str(), O_RDWR
#ifdef O_CLOEXEC
                                      | O_CLOEXEC
#endif
    );
    if (data_fd_ < 0) {
      throw_system_error("could not reopen compacted database");
    }

    stats_.record_count = entries_.size();
    stats_.file_bytes = compacted_size;
    stats_.recovered_tail_bytes = 0;
    stats_.entry_count = entries_.size();
    stats_.live_payload_bytes = live_payload_size(entries_);
  } catch (...) {
    close_noexcept(temporary_fd);
    if (!renamed) {
      ::unlink(temporary_path.c_str());
    }
    throw;
  }
}

}  // namespace kvstore
