#include "kvstore/store.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::string_view version = "1.0.0";

class UsageError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct Arguments {
  std::filesystem::path database{"kvstore.db"};
  std::string command;
  std::vector<std::string> operands;
};

void print_help(std::ostream& output) {
  output << R"(File-Backed Key-Value Store

Usage:
  kvstore [--db PATH] put KEY VALUE
  kvstore [--db PATH] get KEY
  kvstore [--db PATH] delete KEY
  kvstore [--db PATH] list [PREFIX]
  kvstore [--db PATH] stats
  kvstore [--db PATH] compact

Options:
  --db PATH    Database file (default: kvstore.db)
  -h, --help   Show this help
  --version    Show the version
)";
}

Arguments parse_arguments(int argc, char* argv[]) {
  Arguments result;
  int index = 1;
  while (index < argc) {
    const std::string_view argument(argv[index]);
    if (argument == "--db") {
      if (index + 1 >= argc) {
        throw UsageError("--db requires a path");
      }
      result.database = argv[index + 1];
      index += 2;
      continue;
    }
    if (argument == "-h" || argument == "--help") {
      print_help(std::cout);
      std::exit(0);
    }
    if (argument == "--version") {
      std::cout << "kvstore " << version << '\n';
      std::exit(0);
    }
    if (!argument.empty() && argument.front() == '-') {
      throw UsageError("unknown option: " + std::string(argument));
    }
    result.command = argument;
    ++index;
    break;
  }

  if (result.command.empty()) {
    throw UsageError("a command is required");
  }
  while (index < argc) {
    result.operands.emplace_back(argv[index]);
    ++index;
  }
  return result;
}

void require_operand_count(const Arguments& arguments,
                           std::size_t minimum,
                           std::size_t maximum) {
  if (arguments.operands.size() < minimum ||
      arguments.operands.size() > maximum) {
    throw UsageError("wrong number of arguments for '" + arguments.command +
                     "'; run --help for usage");
  }
}

std::string escape_field(std::string_view field) {
  std::string escaped;
  escaped.reserve(field.size());
  for (const char character : field) {
    switch (character) {
      case '\\':
        escaped += "\\\\";
        break;
      case '\t':
        escaped += "\\t";
        break;
      case '\n':
        escaped += "\\n";
        break;
      case '\r':
        escaped += "\\r";
        break;
      default:
        escaped.push_back(character);
        break;
    }
  }
  return escaped;
}

int run(const Arguments& arguments) {
  if (arguments.command == "put") {
    require_operand_count(arguments, 2, 2);
    kvstore::Store store(arguments.database, kvstore::AccessMode::read_write);
    store.put(arguments.operands[0], arguments.operands[1]);
    std::cout << "OK\n";
    return 0;
  }

  if (arguments.command == "get") {
    require_operand_count(arguments, 1, 1);
    kvstore::Store store(arguments.database);
    const auto value = store.get(arguments.operands[0]);
    if (!value.has_value()) {
      std::cerr << "key not found: " << arguments.operands[0] << '\n';
      return 3;
    }
    std::cout << *value << '\n';
    return 0;
  }

  if (arguments.command == "delete") {
    require_operand_count(arguments, 1, 1);
    kvstore::Store store(arguments.database, kvstore::AccessMode::read_write);
    if (!store.erase(arguments.operands[0])) {
      std::cerr << "key not found: " << arguments.operands[0] << '\n';
      return 3;
    }
    std::cout << "DELETED\n";
    return 0;
  }

  if (arguments.command == "list") {
    require_operand_count(arguments, 0, 1);
    const std::string_view prefix =
        arguments.operands.empty() ? std::string_view{} : arguments.operands[0];
    kvstore::Store store(arguments.database);
    for (const auto& [key, value] : store.entries()) {
      if (key.starts_with(prefix)) {
        std::cout << escape_field(key) << '\t' << escape_field(value) << '\n';
      }
    }
    return 0;
  }

  if (arguments.command == "stats") {
    require_operand_count(arguments, 0, 0);
    kvstore::Store store(arguments.database);
    const auto stats = store.stats();
    std::cout << "path: " << arguments.database.string() << '\n'
              << "entries: " << stats.entry_count << '\n'
              << "records: " << stats.record_count << '\n'
              << "file_bytes: " << stats.file_bytes << '\n'
              << "live_payload_bytes: " << stats.live_payload_bytes << '\n'
              << "recoverable_tail_bytes: " << stats.recovered_tail_bytes << '\n';
    return 0;
  }

  if (arguments.command == "compact") {
    require_operand_count(arguments, 0, 0);
    kvstore::Store store(arguments.database, kvstore::AccessMode::read_write);
    const auto before = store.stats().file_bytes;
    store.compact();
    std::cout << "COMPACTED " << before << " -> " << store.stats().file_bytes
              << " bytes\n";
    return 0;
  }

  throw UsageError("unknown command: " + arguments.command);
}

}  // namespace

int main(int argc, char* argv[]) {
  try {
    return run(parse_arguments(argc, argv));
  } catch (const UsageError& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 2;
  } catch (const std::invalid_argument& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 2;
  } catch (const std::exception& error) {
    std::cerr << "storage error: " << error.what() << '\n';
    return 1;
  }
}
