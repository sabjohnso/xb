#include "suite/file_io.hpp"

#include <fstream>
#include <sstream>
#include <system_error>

namespace xb::suite {

  std::string
  read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (file) {
      std::ostringstream text;
      text << file.rdbuf();
      return std::move(text).str();
    } else {
      throw unreadable_file(path);
    }
  }

  void
  write_file(const std::filesystem::path& path, const std::string& text) {
    std::error_code ignored;
    std::filesystem::create_directories(path.parent_path(), ignored);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    if (file.flush()) {
      return;
    } else {
      throw std::runtime_error("cannot write " + path.string());
    }
  }

} // namespace xb::suite
