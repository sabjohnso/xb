#pragma once

/// @file
/// A test on the name of an element.
///
/// A content model asks a name_test about each child element.  A name_test
/// is an exact name, or an XSD 1.1 wildcard (`xs:any`) with a constraint on
/// the namespace, and with a list of excluded names (`notQName`).
///
/// A namespace is a string.  The empty string means "no namespace"
/// (`##local`).
///
/// Meaning.  matches(x) is true for these names x:
///   - exactly(n): x == n
///   - any_namespace(): every x
///   - in_namespaces(S): the x whose namespace is in S
///   - not_in_namespaces(S): the x whose namespace is not in S.  The
///     wildcard `##other` of a schema with target namespace T is
///     not_in_namespaces({T, ""}).
///   - t.excluding(N): the x that t matches and that are not in N
/// The tests hold a direct implementation of this meaning and compare each
/// operation with it (test/unit/validation_name_test_test.cpp in the xb
/// source tree).
///
/// Laws:
///   - exactly(n).matches(x) == (x == n)
///   - any_namespace().matches(x) is true.
///   - in_namespaces(S).matches(x) == (the namespace of x is in S)
///   - not_in_namespaces(S).matches(x) == (the namespace of x is not in S)
///   - t.excluding(N).matches(x) == (t.matches(x) and x is not in N).  So
///     excluding() only removes names.
///   - t.excluding(N1).excluding(N2) == t.excluding(N1 + N2)
///   - Equality is structural.  The order of a list, and a name that a list
///     has two times, do not change the test.  Equal tests match the same
///     names.
///   - matches_nothing() is true exactly when no name matches.  This is so
///     for in_namespaces({}), and for an exact test whose name is excluded.

#include <xb/qname.hpp>

#include <string>
#include <vector>

namespace xb::validation {

  namespace detail {
    class table_stream;
  }

  class name_test {
    friend class detail::table_stream;

  public:
    /// Matches the name `name` only.
    static name_test
    exactly(qname name);

    /// Matches every name (`##any`).
    static name_test
    any_namespace();

    /// Matches the names whose namespace is in `uris`.  The empty string
    /// stands for no namespace (`##local`).
    static name_test
    in_namespaces(std::vector<std::string> uris);

    /// Matches the names whose namespace is not in `uris`.  The empty string
    /// stands for no namespace.
    static name_test
    not_in_namespaces(std::vector<std::string> uris);

    /// The test that matches the names of this test, less the names in
    /// `names` (XSD 1.1 `notQName`).
    name_test
    excluding(std::vector<qname> names) const;

    bool
    matches(const qname& name) const;

    /// True for a test made by exactly(), also after excluding().
    bool
    is_exact() const;

    /// True if no name matches.
    bool
    matches_nothing() const;

    /// Structural equality.
    bool
    operator==(const name_test&) const = default;

  private:
    enum class form : unsigned char { exact, any, in, not_in };

    name_test(form shape, qname name, std::vector<std::string> uris);

    bool
    matches_form(const qname& name) const;

    form form_;
    qname name_;                    // exact
    std::vector<std::string> uris_; // in, not_in: sorted, no repeats
    std::vector<qname> excluded_;   // sorted, no repeats
  };

} // namespace xb::validation
