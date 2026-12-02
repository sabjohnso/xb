#pragma once
/// @file
/// A new empty directory in the temporary directory, removed with the
/// object.

#include <stdlib.h>

#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>

namespace xb::suite::testing {

  class scratch_directory {
  public:
    scratch_directory() {
      auto pattern =
          (std::filesystem::temp_directory_path() / "xb_suite_XXXXXX").string();
      if (mkdtemp(pattern.data()) != nullptr) {
        path_ = pattern;
      } else {
        throw std::runtime_error("cannot create a scratch directory");
      }
    }

    scratch_directory(const scratch_directory&) = delete;
    scratch_directory&
    operator=(const scratch_directory&) = delete;

    ~scratch_directory() {
      std::error_code ignored;
      std::filesystem::remove_all(path_, ignored);
    }

    const std::filesystem::path&
    path() const {
      return path_;
    }

  private:
    std::filesystem::path path_;
  };

} // namespace xb::suite::testing
