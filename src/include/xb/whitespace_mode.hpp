#pragma once

namespace xb {

  // The whitespace rule of a simple type (XSD 1.1 Part 2, 4.3.6).  The
  // order is the order of strength: a derived type can keep or strengthen
  // the rule of its base type, never weaken it (preserve < replace <
  // collapse).
  enum class whitespace_mode { preserve, replace, collapse };

} // namespace xb
