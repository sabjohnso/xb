#pragma once
#include "processor.hpp"

namespace xb::xmlconf_suite {
  class xb_processor final : public processor {
  public:
    check_outcome
    check_well_formed(const input&) const override;
    check_outcome
    validate(const std::string& dtd, const input&) const override;
    check_outcome
    compare_output(const input&, const std::string&, bool third) const override;
  };
} // namespace xb::xmlconf_suite
