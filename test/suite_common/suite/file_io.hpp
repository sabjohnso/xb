#pragma once
/// @file
/// Reads and writes the files of a suite driver: the catalog, the documents
/// and the expectations file.
///
/// Laws (unit/file_io_test.cpp checks them):
///   - read_file gives the bytes of the file, without a change.
///   - read_file throws unreadable_file (a std::runtime_error), with the
///     path in what(), for a file that it cannot open.
///   - write_file creates the missing directories above the file.
///   - write_file throws std::runtime_error, with the path in what(), for a
///     file that it cannot write.
///   - read_file(p) == text after write_file(p, text), for each text.

#include <filesystem>
#include <stdexcept>
#include <string>

namespace xb::suite {

  /// The detail for a file that the driver cannot read.
  inline std::string
  unreadable_message(const std::filesystem::path& path) {
    return "cannot read " + path.string();
  }

  class unreadable_file : public std::runtime_error {
  public:
    explicit unreadable_file(const std::filesystem::path& path)
        : std::runtime_error(unreadable_message(path)) {}
  };

  std::string
  read_file(const std::filesystem::path& path);

  void
  write_file(const std::filesystem::path& path, const std::string& text);

} // namespace xb::suite
