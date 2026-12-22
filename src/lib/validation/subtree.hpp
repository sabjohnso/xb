#pragma once

#include "simple_type_value.hpp"
#include <map>
#include <optional>
#include <string>
#include <vector>
#include <xb/identity_constraint.hpp>
#include <xb/validation/simple_type_checker.hpp>
#include <xb/xml_reader.hpp>

namespace xb::validation::detail {
  struct typed_text {
    std::string text;
    std::optional<value> parsed;
  };

  // Nodes live in the validator's deque. A subtree is only retained while
  // an identity constraint or an assertion needs it.
  struct subtree : typed_text {
    qname name;
    std::map<qname, typed_text> attributes;
    std::vector<const subtree*> children;
    bool nil = false;

    explicit subtree(const xml_reader& event);
    subtree() = default;
  };

  struct value_access {
    static std::optional<value>
    read(const simple_type_checker& checker, std::string_view text,
         const namespace_resolver& resolve);
  };

  std::optional<std::string>
  check_identities(const subtree& root,
                   const std::vector<identity_constraint>& rules);
} // namespace xb::validation::detail
