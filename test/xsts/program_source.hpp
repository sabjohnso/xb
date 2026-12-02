#pragma once
/// @file
/// The source text of the program that checks the generated code of one
/// schema (the library xb_xsts_codegen).  The functions are pure: they do not
/// use the compiler or a file, so a unit test checks them without a build.
///
/// The program reads the root element of the document that its first
/// argument names, selects the binding by the qualified name of the root
/// element, reads the value, writes it with xb::ostream_writer, reads the
/// written text again, and compares the two values with ==.  If it
/// succeeds, it prints the written document to the standard output and gives
/// the status 0.  Otherwise it prints one line about the failed step to the
/// standard error and gives a status that is not 0.
///
/// Laws (unit/program_source_test.cpp checks them):
///   - string_literal(text) is a C++ narrow string literal that has the
///     value `text`, for each text: a quote and a backslash have a
///     backslash before them, a control character and the character 0x7f
///     are three-digit octal escapes, and each other byte is kept.  The
///     literal has no raw control character, so it is on one line.
///   - program_source includes each header, in order, and has one block for
///     each binding, in order, with the literals of the name of the root
///     element, and the read expression and the write statements of the
///     binding.
///   - program_source with no binding is a program that gives the status
///     program_exit_no_binding for each well-formed document and the status
///     program_exit_exception for a document that is not well-formed
///     (unit/program_build_test.cpp checks it with the compiler).

#include <string>
#include <vector>

namespace xb::xsts {

  /// The binding of one root element: the text of C++ that reads and writes
  /// its value (xb::element_binding gives the same pieces).
  struct root_binding {
    std::string namespace_uri;
    std::string local_name;
    std::string cpp_type;
    std::string read_expression;
    std::string write_statements;
  };

  inline constexpr int program_exit_usage = 64;
  inline constexpr int program_exit_no_binding = 2;
  inline constexpr int program_exit_exception = 3;
  inline constexpr int program_exit_unequal = 4;

  std::string
  string_literal(const std::string& text);

  /// `headers` are the file names that the program includes.
  std::string
  program_source(const std::vector<std::string>& headers,
                 const std::vector<root_binding>& bindings);

} // namespace xb::xsts
