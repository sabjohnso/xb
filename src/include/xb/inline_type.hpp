#pragma once
#include <memory>
#include <variant>

namespace xb {
  class simple_type;
  class complex_type;

  // Immutable so that copies of a declaration (including a substitution
  // member inheriting its head's type) refer to the same schema component.
  class inline_type {
    std::variant<std::monostate, std::shared_ptr<const simple_type>,
                 std::shared_ptr<const complex_type>>
        definition_;

  public:
    inline_type() = default;
    explicit inline_type(simple_type type);
    explicit inline_type(complex_type type);

    const simple_type*
    simple() const;
    const complex_type*
    complex() const;
    bool
    operator==(const inline_type&) const;
  };
} // namespace xb
