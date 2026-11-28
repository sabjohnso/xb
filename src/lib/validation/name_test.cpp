#include <xb/validation/name_test.hpp>

#include <algorithm>
#include <utility>

namespace xb::validation {

  namespace {

    // A sorted list without repeats, so that equal tests compare equal
    // and a lookup is a binary search.
    template <typename T>
    std::vector<T>
    normalized(std::vector<T> items) {
      std::sort(items.begin(), items.end());
      items.erase(std::unique(items.begin(), items.end()), items.end());
      return items;
    }

    template <typename T>
    bool
    contains(const std::vector<T>& sorted_items, const T& item) {
      return std::binary_search(sorted_items.begin(), sorted_items.end(), item);
    }

  } // namespace

  name_test::name_test(form shape, qname name, std::vector<std::string> uris)
      : form_(shape), name_(std::move(name)),
        uris_(normalized(std::move(uris))) {}

  // -- Constructors ---------------------------------------------------------

  name_test
  name_test::exactly(qname name) {
    return name_test(form::exact, std::move(name), {});
  }

  name_test
  name_test::any_namespace() {
    return name_test(form::any, qname{}, {});
  }

  name_test
  name_test::in_namespaces(std::vector<std::string> uris) {
    return name_test(form::in, qname{}, std::move(uris));
  }

  name_test
  name_test::not_in_namespaces(std::vector<std::string> uris) {
    return name_test(form::not_in, qname{}, std::move(uris));
  }

  name_test
  name_test::excluding(std::vector<qname> names) const {
    auto result = *this;
    names.insert(names.end(), excluded_.begin(), excluded_.end());
    result.excluded_ = normalized(std::move(names));
    return result;
  }

  // -- Queries --------------------------------------------------------------

  bool
  name_test::matches(const qname& name) const {
    return matches_form(name) && !contains(excluded_, name);
  }

  bool
  name_test::is_exact() const {
    return form_ == form::exact;
  }

  // Only two cases match no name.  An enumerated test with no namespace
  // matches no name.  An exact test matches no name when it excludes its
  // name.  A wildcard of the other forms has a name in a namespace that the
  // finite exclusion list cannot cover.
  bool
  name_test::matches_nothing() const {
    switch (form_) {
      case form::exact:
        return contains(excluded_, name_);
      case form::in:
        return uris_.empty();
      case form::any:
      case form::not_in:
        return false;
    }
    return false;
  }

  bool
  name_test::matches_form(const qname& name) const {
    switch (form_) {
      case form::exact:
        return name == name_;
      case form::any:
        return true;
      case form::in:
        return contains(uris_, name.namespace_uri());
      case form::not_in:
        return !contains(uris_, name.namespace_uri());
    }
    return false;
  }

} // namespace xb::validation
