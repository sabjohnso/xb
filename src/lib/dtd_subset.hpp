#pragma once
#include <expat.h>
#include <functional>
#include <xb/dtd_model.hpp>

namespace xb::detail {
  // The suite supplies a bounded manifest resolver. Library calls never
  // install one. The callback parses a child of the active Expat parser.
  using subset_resolver =
      std::function<int(XML_Parser, const char*, const char*)>;

  struct external_subset {
    std::size_t offset = 0;
    std::string base;
  };

  dtd::document
  parse_subset(const std::string&, const subset_resolver&,
               const external_subset& = {});
} // namespace xb::detail
