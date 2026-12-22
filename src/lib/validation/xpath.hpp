#pragma once

#include "subtree.hpp"
#include <functional>
#include <string>

namespace xb::validation::detail {
  /// Supported XPath 2.0 predicates for assertions and type alternatives.
  /// Unsupported syntax is diagnosed at grammar compilation.
  struct predicate {
    std::string source;
    std::string default_namespace;
    std::function<bool(const subtree&)> evaluate;

    bool
    operator()(const subtree& node) const {
      return evaluate(node);
    }
  };

  predicate
  compile_predicate(std::string_view expression, std::string_view uri = {});
} // namespace xb::validation::detail
