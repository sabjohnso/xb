#include "codegen_processor.hpp"

#include "program_source.hpp"
#include "round_trip_difference.hpp"
#include "schema_loader.hpp"
#include "subprocess.hpp"
#include "suite/file_io.hpp"
#include "suite/grammar_check.hpp"

#include <xb/codegen.hpp>
#include <xb/cpp_writer.hpp>
#include <xb/type_map.hpp>

#include <memory>
#include <sstream>
#include <utility>

namespace xb::xsts {

  namespace {

    namespace fs = std::filesystem;

    std::string
    first_line(const std::string& text) {
      return text.substr(0, text.find('\n'));
    }

    // The first line of a compiler log with an error, or else its first
    // line that is not empty.
    std::string
    first_error_line(const std::string& log) {
      std::istringstream lines(log);
      std::string line;
      std::string first;
      while (std::getline(lines, line)) {
        if (line.find("error:") != std::string::npos) return line;
        if (first.empty()) first = line;
      }
      return first.empty() ? "the compiler failed without a message" : first;
    }

    // The text without "<directory>/".  The name of the temporary directory
    // is different in each run, so a detail that holds it would make the
    // expectations files and the reports different in each run.
    std::string
    without_directory(std::string text, const fs::path& directory) {
      const auto prefix = directory.string() + "/";
      for (auto at = text.find(prefix); at != std::string::npos;
           at = text.find(prefix, at))
        text.erase(at, prefix.size());
      return text;
    }

    // -- The program ----------------------------------------------------------

    std::vector<root_binding>
    root_bindings(const std::vector<element_binding>& bindings) {
      std::vector<root_binding> roots;
      for (const auto& binding : bindings)
        roots.push_back({binding.name.namespace_uri(),
                         binding.name.local_name(), binding.cpp_type,
                         binding.read_expression, binding.write_statements});
      return roots;
    }

    std::vector<std::string>
    header_names(const std::vector<cpp_file>& files) {
      std::vector<std::string> names;
      for (const auto& file : files) {
        if (file.kind == file_kind::header) names.push_back(file.filename);
      }
      return names;
    }

    void
    write_program(const fs::path& directory, const std::vector<cpp_file>& files,
                  const std::vector<element_binding>& bindings) {
      const cpp_writer writer;
      for (const auto& file : files)
        suite::write_file(directory / file.filename, writer.write(file));
      suite::write_file(
          directory / "main.cpp",
          program_source(header_names(files), root_bindings(bindings)));
    }

    // Gives an empty text when the compiler builds the program, and else
    // the first error line.
    std::string
    compile_program(const toolchain& tools, const fs::path& directory) {
      const auto status = run_command(compile_command(tools, directory));
      if (status == 0) {
        return "";
      } else if (status == exit_timeout) {
        return "the compiler did not stop";
      } else {
        return without_directory(
            first_error_line(read_text_or_empty(directory / "compile.log")),
            directory);
      }
    }

    // -- The loaded schema ----------------------------------------------------

    class codegen_loaded_schema final : public loaded_schema {
    public:
      codegen_loaded_schema(validation::grammar grammar, toolchain tools,
                            std::unique_ptr<temporary_directory> directory)
          : grammar_(std::move(grammar)), tools_(std::move(tools)),
            directory_(std::move(directory)) {}

      check_outcome
      check(const fs::path& instance) const override {
        try {
          const auto text = suite::read_file(instance);
          const auto validator =
              suite::check_text(grammar_, instance.string(), text);
          if (validator.result == verdict::valid) {
            return run_round_trip(instance, text);
          } else {
            return validator;
          }
        } catch (const suite::unreadable_file& e) {
          return {verdict::not_checked, e.what()};
        } catch (const std::exception& e) {
          return {verdict::invalid, e.what()};
        }
      }

    private:
      check_outcome
      run_round_trip(const fs::path& instance,
                     const std::string& original) const {
        const auto directory = directory_->path();
        const auto written = directory / "written.xml";
        const auto errors = directory / "program.err";
        const auto status =
            run_captured(tools_.run_time_limit,
                         {(directory / "program").string(), instance.string()},
                         written, errors);
        if (status == 0) {
          return check_written(original, read_text_or_empty(written));
        } else {
          return {verdict::invalid,
                  program_failure(status, read_text_or_empty(errors))};
        }
      }

      check_outcome
      check_written(const std::string& original,
                    const std::string& written) const {
        const auto validator =
            suite::check_text(grammar_, "the written document", written);
        if (validator.result == verdict::valid) {
          const auto path = round_trip_difference(grammar_, original, written);
          if (path.empty()) return validator;
          return {verdict::invalid, "XML differs at " + path};
        } else {
          return {verdict::invalid,
                  "the validator rejects the written document: " +
                      validator.detail};
        }
      }

      static std::string
      program_failure(int status, const std::string& errors) {
        if (status == exit_timeout) {
          return "the program did not stop";
        } else if (!errors.empty()) {
          return first_line(errors);
        } else {
          return "the program failed with status " + std::to_string(status);
        }
      }

      validation::grammar grammar_;
      toolchain tools_;
      std::unique_ptr<temporary_directory> directory_;
    };

    // -- The load -------------------------------------------------------------

    // The generated files, and the program that uses them, for the schemas
    // that the shared loader compiled.
    load_outcome
    build_schema(const toolchain& tools, compiled_documents& compiled) {
      const auto types = type_map::defaults();
      const codegen generator(compiled.schemas, types);
      const auto files = generator.generate();
      const auto bindings = generator.element_bindings();
      auto directory = std::make_unique<temporary_directory>();
      write_program(directory->path(), files, bindings);
      const auto error = compile_program(tools, directory->path());
      if (error.empty()) {
        return {{verdict::valid, ""},
                std::make_unique<codegen_loaded_schema>(
                    std::move(compiled.grammar), tools, std::move(directory))};
      } else {
        return {{verdict::invalid, error}, nullptr};
      }
    }

  } // namespace

  configuration
  codegen_configuration() {
    auto config = xb_configuration();
    config.only_expected_valid = true;
    return config;
  }

  // The guard of the load (a failure is a verdict) is the one of xb_processor.
  // The detail of a failure is the first line of the message.
  load_outcome
  codegen_processor::load(const std::vector<fs::path>& documents) const {
    return guarded_load(
        documents,
        [&](compiled_documents& compiled) {
          return build_schema(tools_, compiled);
        },
        [](const std::exception& error) { return first_line(error.what()); });
  }

} // namespace xb::xsts
