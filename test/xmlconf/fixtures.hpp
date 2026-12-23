#pragma once
#include <filesystem>
#include <set>
#include <string>

namespace xb::xmlconf_suite {
  class fixtures {
  public:
    fixtures() = default; // No entity access.
    fixtures(const std::filesystem::path& suite,
             const std::filesystem::path& manifest);

    struct resource {
      std::filesystem::path path;
      std::string text;
    };

    resource
    load(const std::filesystem::path& base, const std::string& id,
         std::size_t remaining = 1 << 20) const;

  private:
    std::filesystem::path root_;
    std::set<std::filesystem::path> allowed_;
  };
} // namespace xb::xmlconf_suite
