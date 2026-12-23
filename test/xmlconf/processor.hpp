#pragma once
#include "fixtures.hpp"
#include "suite/result.hpp"

namespace xb::xmlconf_suite {
  using suite::check_outcome;
  using suite::verdict;

  // The same original bytes and manifest feed each independent check.
  // Only a syntax error can yield invalid from check_well_formed.
  // Resource failures and unsupported checks give not_checked.
  struct input {
    std::string text;
    std::filesystem::path file;
    const fixtures& resources;
  };

  class processor {
  public:
    virtual ~processor() = default;
    virtual check_outcome
    check_well_formed(const input&) const = 0;
    virtual check_outcome
    validate(const std::string& dtd, const input&) const = 0;

    virtual check_outcome
    compare_output(const input&, const std::string&, bool) const {
      return {verdict::not_checked, "output unsupported"};
    }
  };
} // namespace xb::xmlconf_suite
