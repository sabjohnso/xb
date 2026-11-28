// Helpers that the feature tests of the validator share: load a schema,
// compile a grammar, read through a validating_reader, and make random
// text.

#ifndef XB_TEST_FEATURE_VALIDATION_TEST_SUPPORT_HPP
#define XB_TEST_FEATURE_VALIDATION_TEST_SUPPORT_HPP

#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/validating_reader.hpp>
#include <xb/validation/validation_error.hpp>
#include <xb/validation/validator.hpp>

#include <rapidcheck.h>

#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifndef XB_VALIDATION_SCHEMA_DIR
#error "XB_VALIDATION_SCHEMA_DIR must name the directory of the test schemas"
#endif

namespace xb_test {

  // -- Schema and grammar ----------------------------------------------------

  inline xb::schema_set
  load_schema(const std::string& file_name) {
    std::ifstream file(std::string(XB_VALIDATION_SCHEMA_DIR) + "/" + file_name);
    std::stringstream text;
    text << file.rdbuf();
    xb::expat_reader reader(text.str());
    xb::schema_parser parser;
    xb::schema_set set;
    set.add(parser.parse(reader));
    set.resolve();
    return set;
  }

  inline xb::validation::grammar
  compile_grammar(const std::string& file_name) {
    return xb::validation::grammar::compile(load_schema(file_name));
  }

  // -- Reading ---------------------------------------------------------------

  // In each function, "read" is a callable that takes an xml_reader&, moves it
  // to the root element, and returns the value that the generated function
  // reads.

  template <typename Value>
  struct validated_read {
    Value value;
    std::vector<xb::validation::validation_error> errors;
  };

  template <typename Read>
  auto
  read_plain(const std::string& xml, Read read) {
    xb::expat_reader raw(xml);
    return read(raw);
  }

  template <typename Read>
  auto
  read_collecting(const xb::validation::grammar& grammar,
                  const std::string& xml, Read read) {
    xb::expat_reader raw(xml);
    xb::validation::collect_errors errors;
    xb::validation::validator validator(grammar, errors);
    xb::validation::validating_reader reader(raw, validator);
    auto value = read(reader);
    reader.read(); // the end of the document goes to the validator
    return validated_read<decltype(value)>{std::move(value), errors.errors()};
  }

  template <typename Read>
  auto
  read_throwing(const xb::validation::grammar& grammar, const std::string& xml,
                Read read) {
    xb::expat_reader raw(xml);
    xb::validation::throw_on_first_error errors;
    xb::validation::validator validator(grammar, errors);
    xb::validation::validating_reader reader(raw, validator);
    auto value = read(reader);
    reader.read();
    return value;
  }

  // -- Random text -----------------------------------------------------------

  // Text for the content of an element: letters, digits, spaces, tabs, and
  // the characters that the writer must escape.  The text can be empty.
  inline rc::Gen<std::string>
  element_text() {
    return rc::gen::container<std::string>(
        rc::gen::elementOf(std::string("abcXYZ019 \t&<>\"'")));
  }

  // Text for the value of an attribute.  A tab in an attribute value changes
  // to a space when a parser reads it, so this text has no tab.
  inline rc::Gen<std::string>
  attribute_text() {
    return rc::gen::container<std::string>(
        rc::gen::elementOf(std::string("abcXYZ019 &<>\"'")));
  }

} // namespace xb_test

#endif
