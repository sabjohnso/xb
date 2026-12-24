#pragma once

#include <xb/cpp_code.hpp>
#include <xb/naming.hpp>
#include <xb/qname.hpp>
#include <xb/schema_set.hpp>
#include <xb/type_map.hpp>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace xb {

  /// How the generated code reads and writes one global element.
  ///
  /// Laws:
  ///  - The names in `cpp_type`, `read_expression` and `write_statements`
  ///    are the names that `codegen::generate` uses. They are complete
  ///    names. Code outside of every namespace can use them when it
  ///    includes `header`.
  ///  - `read_expression` uses the variable `reader` (`xb::xml_reader&`).
  ///    The reader is on the start tag of the element. The expression gives
  ///    a value of `cpp_type`.
  ///  - `write_statements` use the variable `value` (`const cpp_type&`) and
  ///    the variable `writer` (`xb::xml_writer&`). They write the start tag,
  ///    the namespace declaration, the content and the end tag of the
  ///    element. When `writer` is empty, the output is a complete document.
  ///  - Reading the output of `write_statements` with `read_expression`
  ///    gives a value that is equal to `value`.
  ///
  /// Evidence for the last law: the tests in
  /// `test/feature/codegen_compile_test.cpp` check it for the kinds of type
  /// that the tests contain (complex types, anonymous complex types,
  /// built-in simple types, anonymous simple types, restrictions with
  /// facets, enumerations, restrictions of enumerations and unions). The
  /// tests do not check the other kinds of type. The W3C XSTS run of the
  /// generated code (PLAN.org, feature-xsts-codegen-round-trip) measures
  /// them.
  struct element_binding {
    qname name;                   ///< The global element.
    std::string cpp_type;         ///< The C++ type of its value.
    std::string header;           ///< The generated header that declares it.
    std::string read_expression;  ///< C++ expression that reads the element.
    std::string write_statements; ///< C++ statements that write the element.

    /// The names of the variables in `read_expression` and
    /// `write_statements`. A consumer declares variables with these names
    /// and does not depend on literal strings.
    static constexpr const char* reader_variable =
        "reader"; ///< xb::xml_reader&
    static constexpr const char* writer_variable =
        "writer";                                          ///< xb::xml_writer&
    static constexpr const char* value_variable = "value"; ///< const cpp_type&
  };

  class codegen {
    struct resolver_factory;

    const schema_set& schemas_;
    const type_map& types_;
    codegen_options options_;
    // All documents contributing to one namespace share an allocation.
    std::map<qname, std::string> cpp_names_;
    std::map<std::string, std::set<std::string>> names_by_namespace_;
    // The first declaration of each ordered sequence of XSD member types.
    std::map<qname, qname> union_owners_;
    // The lexical parsers can differ even when the C++ overload is identical.
    std::set<qname> union_formatters_;

  public:
    codegen(const schema_set& schemas, const type_map& types,
            codegen_options options = {});

    std::vector<cpp_file>
    generate() const;

    /// The writer argument names the xml_writer variable in the caller.
    /// One binding for each global element of each schema that is not
    /// abstract. Simple elements use their mapped value and complex elements
    /// use the generated type. A nillable declaration wraps that value in
    /// xb::nillable<T>. A nil value retains its attributes. anyType maps to
    /// an xb::any_element including the outer tag. Its content is opaque.
    /// Text and attribute values retain their spelling, so prefixes inside
    /// them cannot be interpreted after rewriting without a schema.
    std::vector<element_binding>
    element_bindings(
        const std::string& writer = element_binding::writer_variable) const;
  };

} // namespace xb
