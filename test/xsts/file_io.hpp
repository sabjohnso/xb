#pragma once
/// @file
/// Reads and writes the files of the XSTS driver: the suite metadata, the
/// schema and instance documents, and the expectations file.
///
/// Laws (unit/driver_test.cpp and unit/xb_processor_test.cpp check them):
///   - read_file gives the bytes of the file, without a change.
///   - read_file throws unreadable_file, with the path in what(), for a
///     file that it cannot open.
///   - write_file throws std::runtime_error, with the path in what(), for a
///     file that it cannot write.

#include <filesystem>
#include <stdexcept>
#include <string>

namespace xb::xsts {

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

} // namespace xb::xsts
