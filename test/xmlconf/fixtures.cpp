#include "fixtures.hpp"
#include "suite/file_io.hpp"
#include <fstream>
#include <sstream>

namespace xb::xmlconf_suite {
  namespace fs = std::filesystem;

  fixtures::fixtures(const fs::path& suite, const fs::path& manifest)
      : root_(fs::absolute(suite).lexically_normal()) {
    std::istringstream lines(suite::read_file(manifest));
    for (std::string line; std::getline(lines, line);) {
      if (line.ends_with('\r')) line.pop_back();
      if (line.empty() || line.front() == '#') continue;
      const fs::path path(line);
      if (path.is_relative() && path.lexically_normal() == path &&
          *path.begin() != "..")
        allowed_.insert(path);
      else
        throw std::runtime_error("invalid fixture path: " + line);
    }
  }

  fixtures::resource
  fixtures::load(const fs::path& base, const std::string& id,
                 std::size_t remaining) const {
    const auto denied = "external resource disallowed: " + id;
    if (allowed_.empty() || id.find_first_of(":\\?#%") != id.npos ||
        fs::path(id).has_root_path())
      throw std::runtime_error(denied);
    const auto path =
        (fs::absolute(base).parent_path() / id).lexically_normal();
    const auto relative = path.lexically_relative(root_);
    if (!allowed_.contains(relative)) throw std::runtime_error(denied);
    std::error_code ec;
    const auto canonical = fs::canonical(path, ec);
    if (ec || !fs::is_regular_file(canonical))
      throw std::runtime_error("external resource unavailable: " + id);
    if (canonical != fs::canonical(root_) / relative)
      throw std::runtime_error(denied);
    const auto bytes = fs::file_size(canonical);
    if (bytes > remaining)
      throw std::runtime_error("external expansion byte limit");
    std::string text(bytes, '\0');
    std::ifstream in(canonical, std::ios::binary);
    if (in.read(text.data(), static_cast<std::streamsize>(bytes)))
      return {path, std::move(text)};
    throw std::runtime_error("external resource unavailable: " + id);
  }
} // namespace xb::xmlconf_suite
