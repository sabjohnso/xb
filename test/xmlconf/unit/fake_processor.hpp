#pragma once
/// @file
/// A processor for the unit tests of the runner and the driver.
///
/// check_well_formed accepts a document that contains "<doc/>" or
/// "<doc><item>" (the fixtures with a closed root element), and refuses each
/// other document with the detail "fake refusal".  validate gives
/// not_checked, with a detail that starts with "cannot read the DTD", for a
/// DTD that contains "unreadable-dtd"; invalid for a document that contains
/// "<other/>"; and valid for each other document.  The processor records the
/// calls.

#include "processor.hpp"

#include <string>
#include <utility>
#include <vector>

namespace xb::xmlconf_suite::testing {

  class fake_processor final : public processor {
  public:
    check_outcome
    check_well_formed(const input& source) const override {
      const auto& document = source.text;
      well_formed_calls.push_back(document);
      const bool closed = document.find("<doc/>") != std::string::npos ||
                          document.find("<doc><item>") != std::string::npos;
      return closed ? check_outcome{verdict::valid, ""}
                    : check_outcome{verdict::invalid, "fake refusal"};
    }

    check_outcome
    validate(const std::string& dtd, const input& source) const override {
      const auto& document = source.text;
      validate_calls.emplace_back(dtd, document);
      if (dtd.find("unreadable-dtd") != std::string::npos) {
        return {verdict::not_checked, "cannot read the DTD: fake"};
      } else if (document.find("<other/>") != std::string::npos) {
        return {verdict::invalid, "fake error"};
      } else {
        return {verdict::valid, ""};
      }
    }

    mutable std::vector<std::string> well_formed_calls;
    mutable std::vector<std::pair<std::string, std::string>> validate_calls;
  };

} // namespace xb::xmlconf_suite::testing
