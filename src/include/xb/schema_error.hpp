#pragma once

#include <stdexcept>

namespace xb {

  /// A document or schema that cannot be parsed or resolved.
  struct schema_input_error : std::runtime_error {
    using std::runtime_error::runtime_error;
  };

  /// A schema construct outside the implemented subset. This outcome
  /// establishes neither validity nor invalidity of the schema.
  struct unsupported_schema : std::invalid_argument {
    using std::invalid_argument::invalid_argument;
  };

} // namespace xb
