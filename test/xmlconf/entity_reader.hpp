#pragma once
#include "expat_parser.hpp"
#include "processor.hpp"
#include <map>
#include <set>
#include <xb/dtd_model.hpp>
#include <xb/validation/grammar.hpp>

namespace xb::xmlconf_suite {
  // Resource failures never count as syntax errors.
  struct unavailable : std::runtime_error {
    using std::runtime_error::runtime_error;
  };

  struct output_info {
    bool third = false;
    std::map<std::size_t, std::string> instructions;
    std::map<std::string, std::string> notations, entities;
    std::set<std::string> element_only;
  };

  dtd::document
  read_subset(const input&, const std::string&);
  detail::expat::event_reader
  read_instance(const input&, const validation::grammar&);

  detail::expat::event_reader
  read_input(const input& doc, output_info* info = nullptr);
} // namespace xb::xmlconf_suite
