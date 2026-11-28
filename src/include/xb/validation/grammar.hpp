#pragma once

/// @file
/// The compiled form of a schema set.
///
/// A grammar holds all that the validator needs to check a document: the
/// content model of each complex type, the checker of each simple type, the
/// rules for attributes, and the table of global elements.  The compiler
/// does its work one time.  Then many validators can use the grammar.
///
/// Laws (test/unit/validation_grammar_test.cpp and
/// test/unit/validation_validator_test.cpp check them):
///   - compile() throws std::invalid_argument exactly when the schema set
///     has a reference that does not resolve, a facet value or a pattern
///     that is not valid, a cycle (a group, an attribute group or a base
///     type that contains itself), or a type alternative with a test
///     outside the subset (@name = 'value' and @name != 'value').
///     Otherwise it returns a grammar.
///   - A grammar is immutable.  A copy shares the compiled data with the
///     original.  The grammar does not refer to the schema_set after
///     compile() returns.
///   - The number of validators and the number of documents do not change a
///     grammar.  The errors for a document are the same for a fresh grammar
///     and for a grammar that validated other documents before.
///   - A grammar is safe to share between threads.
///
/// Features of the validator (test/unit/validation_features_test.cpp):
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
///   - Conditional type assignment with the tests of the subset.  A test is
///     false when the attribute is absent (cta_test.hpp in the library
///     source defines this one meaning, and the readers that xb generates
///     use it).
///
/// Limits (PLAN.org lists them as the feature "XSD 1.1 features beyond the
/// first version"):
///   - xs:assert and xs:assertion are not evaluated by the streaming
///     validator.  The generated validate_<Type>() functions evaluate the
///     supported subset.
///   - explicitTimezone is not checked.
///   - defaultAttributes is not applied.
///   - A substitution group has one head.  A member that has more than one
///     head is not supported, and the type of a member whose head is in
///     another schema document is not supported.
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
///   - The schema parser reads no notNamespace and no notQName.  A schema
///     that is built with the classes of xb can use them (wildcard::
///     except_namespaces and wildcard::except_names).

#include <xb/schema_set.hpp>
#include <xb/validation/simple_type_checker.hpp>

#include <memory>

namespace xb::validation {

  /// Options of grammar::compile.
  struct grammar_options {
    simple_type_options simple_types;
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

  private:
    explicit grammar(std::shared_ptr<const impl> compiled);

    // The library reads the compiled data through this one type.
    friend struct detail::grammar_access;

    std::shared_ptr<const impl> impl_;
  };

} // namespace xb::validation
