#pragma once

#include <string>

namespace xb {

  struct assertion {
    std::string test;
    std::string default_namespace = {};

    bool
    operator==(const assertion&) const = default;
  };

} // namespace xb
