#pragma once

#include <xb/schema_set.hpp>

#include <algorithm>
#include <stdexcept>
#include <vector>

namespace xb {
  // Preserve restriction steps. Patterns within a step are alternatives,
  // whereas constraints on separate steps must all hold.
  inline std::vector<const simple_type*>
  restriction_chain(const schema_set& schemas, const simple_type& type) {
    std::vector<const simple_type*> steps;
    for (auto* step = &type; step;
         step = schemas.find_simple_type(step->base_type_name())) {
      if (std::ranges::find(steps, step) != steps.end())
        throw std::runtime_error("Cyclic restriction of " +
                                 type.name().local_name());
      steps.push_back(step);
    }
    return steps;
  }
} // namespace xb
