#pragma once

#include <map>
#include <string>
#include <string_view>

namespace xb {
  /// Bindings used by a lexical value, including the default namespace.
  struct value_namespaces {
    std::map<std::string, std::string, std::less<>> bindings;

    std::string_view
    operator()(std::string_view prefix) const {
      const auto it = bindings.find(prefix);
      return it == bindings.end() ? std::string_view{} : it->second;
    }

    bool
    operator==(const value_namespaces&) const = default;
  };
} // namespace xb
