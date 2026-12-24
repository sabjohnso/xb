#include <xb/namespace_uri.hpp>
#include <xb/test_harness_generator.hpp>

#include <xb/codegen.hpp>
#include <xb/complex_type.hpp>
#include <xb/content_type.hpp>
#include <xb/element_decl.hpp>
#include <xb/model_group.hpp>
#include <xb/naming.hpp>
#include <xb/simple_type.hpp>
#include <xb/test_value_generator.hpp>
#include <xb/test_vector_generator.hpp>
#include <xb/type_map.hpp>

#include <algorithm>
#include <ostream>
#include <sstream>
#include <string>

namespace xb {

  namespace {

    std::string
    cpp_field_name(const qname& xsd_name) {
      return to_cpp_identifier(xsd_name.local_name());
    }

    std::string
    escape_string_literal(const std::string& s) {
      std::string result;
      result.reserve(s.size() + 2);
      result += '"';
      for (char c : s) {
        switch (c) {
          case '"':
            result += "\\\"";
            break;
          case '\\':
            result += "\\\\";
            break;
          case '\n':
            result += "\\n";
            break;
          case '\t':
            result += "\\t";
            break;
          default:
            result += c;
        }
      }
      result += '"';
      return result;
    }

    // Check if a C++ type is a string type (needs quoting).
    bool
    is_string_cpp_type(const std::string& cpp_type) {
      return cpp_type == "std::string" || cpp_type == "std::string_view";
    }

    // Format a value literal appropriate for its C++ type.
    std::string
    format_value_literal(const std::string& xml_text,
                         const std::string& cpp_type) {
      if (is_string_cpp_type(cpp_type)) return escape_string_literal(xml_text);
      if (cpp_type == "bool") {
        return (xml_text == "true" || xml_text == "1") ? "true" : "false";
      }
      // Numeric types: XML text is a valid C++ literal
      if (xml_text.empty()) return "0";
      return xml_text;
    }

    // Resolve an XSD type name to its C++ type by walking the derivation
    // chain until a built-in type with a known mapping is found.
    std::string
    resolve_xsd_type(const qname& type_name, const schema_set& schemas,
                     const type_map& types) {
      // Direct XSD built-in?
      if (type_name.namespace_uri() == namespace_uri::xsd) {
        auto* mapping = types.find(type_name.local_name());
        if (mapping) return mapping->cpp_type;
        return "std::string";
      }

      // Walk the simple type derivation chain.
      const auto* st = schemas.find_simple_type(type_name);
      if (st && st->base_type_name() != qname{}) {
        return resolve_xsd_type(st->base_type_name(), schemas, types);
      }

      return "std::string";
    }

    // Look up the C++ type for a field by finding it in the parent complex
    // type.
    std::string
    resolve_field_cpp_type(const qname& field_name, const qname& parent_type,
                           const schema_set& schemas, const type_map& types) {
      const auto* ct = schemas.find_complex_type(parent_type);
      if (!ct) return "std::string";

      // Check attributes
      for (const auto& attr : ct->attributes()) {
        if (attr.name == field_name) {
          return resolve_xsd_type(attr.type_name, schemas, types);
        }
      }

      // Check elements in the content model
      const auto& content = ct->content();
      if (content.kind != content_kind::element_only &&
          content.kind != content_kind::mixed)
        return "std::string";
      const auto* cc = std::get_if<complex_content>(&content.detail);
      if (!cc || !cc->content_model) return "std::string";

      for (const auto& p : cc->content_model->particles()) {
        if (const auto* elem = std::get_if<element_decl>(&p.term)) {
          if (elem->name() == field_name) {
            return resolve_xsd_type(elem->type_name(), schemas, types);
          }
        }
      }
      return "std::string";
    }

    void
    write_field_assignment(std::ostream& out, const std::string& var,
                           const test_field_value& field,
                           const qname& parent_type, const schema_set& schemas,
                           const type_map& types) {
      const auto& fname = cpp_field_name(field.field_name);
      auto cpp_type =
          resolve_field_cpp_type(field.field_name, parent_type, schemas, types);

      if (const auto* val = std::get_if<std::string>(&field.content)) {
        out << "  " << var << "." << fname << " = "
            << format_value_literal(*val, cpp_type) << ";\n";
      } else if (const auto* repeated =
                     std::get_if<std::vector<std::vector<test_field_value>>>(
                         &field.content)) {
        for (const auto& instance : *repeated) {
          for (const auto& f : instance) {
            if (const auto* v = std::get_if<std::string>(&f.content)) {
              out << "  " << var << "." << fname << ".push_back("
                  << format_value_literal(*v, cpp_type) << ");\n";
            }
          }
        }
      }
    }

    void
    write_test_case(std::ostream& out, const test_vector& vec,
                    const element_binding& binding, const qname& type_name,
                    const schema_set& schemas, const type_map& types) {
      const auto& elem_local = binding.name.local_name();
      const auto* value = element_binding::value_variable;
      const auto* reader = element_binding::reader_variable;

      out << "TEST_CASE("
          << escape_string_literal(elem_local + ": " + vec.label)
          << ", \"[auto][" << elem_local << "]\") {\n";

      out << "  " << binding.cpp_type << " " << value << "{};\n";
      for (const auto& field : vec.fields)
        write_field_assignment(out, value, field, type_name, schemas, types);

      out << "\n  std::ostringstream os;\n";
      out << "  {\n";
      out << "    xb::ostream_writer " << element_binding::writer_variable
          << "(os);\n";
      std::istringstream statements(binding.write_statements);
      for (std::string line; std::getline(statements, line);)
        out << "    " << line << "\n";
      out << "  }\n\n";

      out << "  xb::expat_reader " << reader << "(os.str());\n";
      out << "  " << reader << ".read();\n";
      out << "  auto parsed = " << binding.read_expression << ";\n\n";
      out << "  REQUIRE(" << value << " == parsed);\n";
      out << "}\n\n";
    }

  } // namespace

  test_harness_generator::test_harness_generator(const schema_set& schemas)
      : schemas_(schemas) {}

  void
  test_harness_generator::generate(const qname& element_name, std::ostream& out,
                                   const test_vector_options& opts) const {
    const auto* elem = schemas_.find_element(element_name);
    if (!elem) return;

    test_value_generator val_gen(schemas_);
    test_vector_generator vec_gen(schemas_, val_gen);
    auto vectors = vec_gen.generate(element_name, opts);
    if (vectors.empty()) return;

    const auto types = type_map::defaults();
    const auto bindings = codegen(schemas_, types).element_bindings();
    const auto binding =
        std::ranges::find(bindings, element_name, &element_binding::name);
    if (binding == bindings.end()) return;

    // Write file header
    out << "// Auto-generated by xb test-vectors\n";
    out << "// DO NOT EDIT — regenerate from schema\n\n";

    out << "#include <catch2/catch_test_macros.hpp>\n";
    out << "#include <xb/ostream_writer.hpp>\n";
    out << "#include <xb/expat_reader.hpp>\n";
    out << "#include <xb/qname.hpp>\n";
    out << "#include <sstream>\n";
    out << "#include <string>\n";

    out << "#include \"" << binding->header << "\"\n\n";

    for (const auto& vec : vectors)
      write_test_case(out, vec, *binding, elem->type_name(), schemas_, types);
  }

} // namespace xb
