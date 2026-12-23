#pragma once

#include <xb/rng_pattern.hpp>

#include <functional>
#include <string>

namespace xb {

  using rng_file_resolver = std::function<std::string(const std::string& href)>;

  /// Simplify a pattern fragment without requiring a document start.
  rng::pattern
  rng_simplify_fragment(rng::pattern input);

  /// Resolve schemas only through the supplied callback. Relative references
  /// use the containing document URI and any intervening xml:base attributes.
  rng::pattern
  rng_simplify(rng::pattern input, const rng_file_resolver& resolver = {},
               const std::string& base_uri = {});

} // namespace xb
