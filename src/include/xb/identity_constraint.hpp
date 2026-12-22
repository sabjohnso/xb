#pragma once

#include <vector>
#include <xb/qname.hpp>

namespace xb {
  enum class identity_kind { key, unique, keyref };

  /// One branch of the XPath subset for selectors and fields.
  struct identity_path {
    bool descendants = false;
    bool attribute = false;
    std::vector<qname> steps;
    bool
    operator==(const identity_path&) const = default;
  };

  using identity_query = std::vector<identity_path>;

  struct identity_constraint {
    identity_kind kind = identity_kind::key;
    qname name;
    qname refer;
    identity_query selector;
    std::vector<identity_query> fields;
    bool
    operator==(const identity_constraint&) const = default;
  };
} // namespace xb
