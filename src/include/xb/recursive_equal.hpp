#pragma once
#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace xb {
  // Cycle-breaking pointers in generated trees own values. Compare their
  // contents, including those inside repeated and optional choice branches.
  struct recursive_equal {
    template <class T>
    bool
    operator()(const T& a, const T& b) const {
      return a == b;
    }

    template <class T>
    bool
    operator()(const std::unique_ptr<T>& a, const std::unique_ptr<T>& b) const {
      return a && b ? (*this)(*a, *b) : !a && !b;
    }

    template <class T>
    bool
    operator()(const std::optional<T>& a, const std::optional<T>& b) const {
      return a && b ? (*this)(*a, *b) : !a && !b;
    }

    template <class T>
    bool
    operator()(const std::vector<T>& a, const std::vector<T>& b) const {
      if (a.size() == b.size()) {
        for (std::size_t i = 0; i < a.size(); ++i)
          if (!(*this)(a[i], b[i])) return false;
        return true;
      } else
        return false;
    }

    template <class... T>
    bool
    operator()(const std::variant<T...>& a, const std::variant<T...>& b) const {
      if (a.index() != b.index()) return false;
      if (a.valueless_by_exception()) return true;
      return [&]<std::size_t... I>(std::index_sequence<I...>) {
        return ((a.index() == I && (*this)(std::get<I>(a), std::get<I>(b))) ||
                ...);
      }(std::index_sequence_for<T...>{});
    }
  };
} // namespace xb
