#include "program_source.hpp"

#include <cstdio>

namespace xb::xsts {

  namespace {

    // The block of the program for the root element of one binding.
    std::string
    binding_block(const root_binding& binding) {
      return "    if (reader.name() == xb::qname(" +
             string_literal(binding.namespace_uri) + ", " +
             string_literal(binding.local_name) +
             ")) {\n"
             "      const " +
             binding.cpp_type + " value = " + binding.read_expression +
             ";\n"
             "      stage = \"writing\";\n"
             "      std::ostringstream os;\n"
             "      {\n"
             "        xb::ostream_writer writer(os);\n"
             "        " +
             binding.write_statements +
             "\n      }\n"
             "      const std::string written = os.str();\n"
             "      stage = \"reading the written document\";\n"
             "      {\n"
             "        xb::expat_reader reader(written);\n"
             "        reader.read();\n"
             "        if (!(" +
             binding.read_expression +
             " == value)) {\n"
             "          std::cerr << \"the value of the written document is "
             "not equal to the first value\\n\";\n"
             "          return " +
             std::to_string(program_exit_unequal) +
             ";\n"
             "        }\n"
             "      }\n"
             "      std::cout << written;\n"
             "      return 0;\n"
             "    }\n";
    }

    std::string
    program_start(const std::vector<std::string>& headers) {
      std::string source = "#include <xb/expat_reader.hpp>\n"
                           "#include <xb/ostream_writer.hpp>\n";
      for (const auto& header : headers)
        source += "#include \"" + header + "\"\n";
      source += "#include <exception>\n"
                "#include <fstream>\n"
                "#include <iostream>\n"
                "#include <sstream>\n"
                "#include <string>\n"
                "int main(int argc, char** argv) {\n"
                "  if (argc != 2) {\n"
                "    std::cerr << \"usage: program <document>\\n\";\n"
                "    return " +
                std::to_string(program_exit_usage) +
                ";\n"
                "  }\n"
                "  std::ifstream file(argv[1], std::ios::binary);\n"
                "  std::ostringstream buffer;\n"
                "  buffer << file.rdbuf();\n"
                "  const std::string text = buffer.str();\n"
                "  const char* stage = \"reading\";\n"
                "  try {\n"
                "    xb::expat_reader reader(text);\n"
                "    reader.read();\n";
      return source;
    }

    std::string
    program_end() {
      return "    std::cerr << \"no binding for the root element \" << "
             "reader.name() << '\\n';\n"
             "    return " +
             std::to_string(program_exit_no_binding) +
             ";\n"
             "  } catch (const std::exception& e) {\n"
             "    std::cerr << stage << \" failed: \" << e.what() << '\\n';\n"
             "    return " +
             std::to_string(program_exit_exception) +
             ";\n"
             "  } catch (...) {\n"
             "    std::cerr << stage << \" failed: unknown exception\\n\";\n"
             "    return " +
             std::to_string(program_exit_exception) +
             ";\n"
             "  }\n"
             "}\n";
    }

  } // namespace

  std::string
  string_literal(const std::string& text) {
    std::string literal = "\"";
    for (const char c : text) {
      if (c == '"' || c == '\\') {
        literal += '\\';
        literal += c;
      } else if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) {
        char octal[5];
        std::snprintf(octal, sizeof octal, "\\%03o",
                      static_cast<unsigned>(static_cast<unsigned char>(c)));
        literal += octal;
      } else {
        literal += c;
      }
    }
    return literal + "\"";
  }

  std::string
  program_source(const std::vector<std::string>& headers,
                 const std::vector<root_binding>& bindings) {
    std::string source = program_start(headers);
    for (const auto& binding : bindings)
      source += binding_block(binding);
    return source + program_end();
  }

} // namespace xb::xsts
