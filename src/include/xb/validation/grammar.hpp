#pragma once

/// @file
/// The compiled form of a schema set.
///
/// A grammar holds all that the validator needs to check a document: the
/// content model of each complex type, the checker of each simple type, the
/// rules for attributes, and the table of global elements.  The compiler
/// does its work one time.  Then many validators can use the grammar.
///
/// Laws (in the xb source tree, test/unit/validation_grammar_test.cpp and
/// test/unit/validation_validator_test.cpp check them):
///   - compile() throws std::invalid_argument exactly when the schema set
///     has a reference that does not resolve, a facet value or a pattern
///     that is not valid, a cycle (a group, an attribute group or a base
///     type that contains itself), or a type alternative with a test
///     outside the supported XPath subset.
///     Otherwise it returns a grammar.
///   - A grammar is immutable.  A copy shares the compiled data with the
///     original.  The grammar does not refer to the schema_set after
///     compile() returns.
///   - The number of validators and the number of documents do not change a
///     grammar.  The errors for a document are the same for a fresh grammar
///     and for a grammar that validated other documents before.
///   - A grammar is safe to share between threads.
///
/// Features of the validator (in the xb source tree,
/// test/unit/validation_features_test.cpp checks them):
///   - xsi:type.  The named type must exist, and it must derive from the
///     type of the declaration (restriction, extension, or membership of a
///     union).  The type that the conditional type assignment selects is the
///     type of the declaration for this check.  An abstract type is an error.
///   - xsi:nil.  The declaration must be nillable, also for the value false,
///     and for the value true it must be without a fixed value.
///   - Substitution groups.  A particle for an element accepts the element
///     and each member of its group, if the element or the member is not
///     abstract.  The declaration of the member checks it.
///   - Wildcards.  An element wildcard and an attribute wildcard check the
///     namespace, and apply processContents (strict, lax, skip).  The
///     wildcard of an attribute group, and the wildcard of a base type, are
///     in the wildcard of the type.
///   - Open content, and the default open content of a schema.  An element
///     goes to the open content only when the content model has no leaf for
///     it.
///   - An xs:all that extends an xs:all is one all group.  Another extension
///     is the sequence of the content of the base and the own content.
///   - Derivation controls, multiple substitution heads, explicitTimezone,
///     default attributes and wildcard namespace and name exclusions.
///   - Keys, unique constraints and key references within an element scope.
///   - Assertions and type alternatives support comparisons, boolean
///     operators, exists(), empty(), not(), count(), unprefixed attributes,
///     child names and $value. Alternatives use only the start tag.
///
/// Limits:
///   - XPath syntax outside this subset raises unsupported_schema.
///     Generated binding readers still use the narrower parse_cta_test syntax.
///   - Identity paths support child and attribute steps, unions, wildcards
///     and an initial .//. Constraint references using ref are unsupported.
///   - xsi:type can name an anonymous type, through the name that the schema
///     reader gives to it ({tns}<name>_type).  The schema model does not
///     mark a type as anonymous, so the validator cannot refuse this name.
///   - The size of the state of the content model has a limit.  See
///     validator.hpp.
///   - A wildcard with processContents strict or lax uses the global
///     declaration of the name.  It does not use xsi:type to find a type for
///     an element that has no global declaration.
///   - The list of the elements that can come next in an error message names
///     a wildcard only as "an element that the wildcard allows", not by its
///     namespace constraint.
///   - notQName tokens ##defined and ##definedSibling require declaration
///     context and are diagnosed as unsupported by the schema parser.

#include <xb/schema_error.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/simple_type_checker.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

namespace xb::validation {

  /// Options of grammar::compile.
  struct grammar_options {
    simple_type_options simple_types;
    /// Maximum derivative size is floor + factor * original node count.
    /// A zero factor sets a fixed limit. Overflow saturates at SIZE_MAX.
    std::size_t state_size_floor = 4096;
    std::size_t state_size_factor = 16;
  };

  namespace detail {
    struct grammar_access;
  }

  /// The immutable compiled form of a schema set.
  class grammar {
  public:
    /// The compiled data.  Its definition is private to the library.
    struct impl;

    /// Compiles `schemas`.
    /// @throws std::invalid_argument for a schema that it cannot compile
    ///         (an unresolved reference, a bad facet, a bad pattern, a cycle).
    static grammar
    compile(const schema_set& schemas, const grammar_options& options = {});

    /// Versioned, binary C++ generation data. The loader accepts only
    /// trusted tables emitted by this library for the same target.
    std::string
    tables() const;
    static grammar
    from_trusted_tables(std::string_view data);
    std::string
    cpp_header() const;

  private:
    explicit grammar(std::shared_ptr<const impl> compiled);

    // The library reads the compiled data through this one type.
    friend struct detail::grammar_access;

    std::shared_ptr<const impl> impl_;
  };

} // namespace xb::validation
