#pragma once
/// @file
/// The XSTS processor that checks the code that xb generates (the library
/// xb_xsts_codegen).  The validator run (xb_processor.hpp) checks only the
/// validator.  This processor checks that the generated C++ types can read
/// and write the documents of the schema.
///
/// load reads the schema documents as xb_processor does (the same rules for
/// include and import), compiles the validation grammar, runs xb::codegen in
/// header-only mode, and writes the files to a new temporary directory.  It
/// also writes a program, main.cpp (program_source.hpp describes it).  load
/// compiles and links the program one time.
///
/// The library does not choose the compiler.  The executable gives the
/// toolchain (toolchain.hpp; codegen_toolchain.hpp gives the one of the CMake
/// build).  The schema load is the one of xb_processor (schema_loader.hpp).
///
/// Verdicts (unit/codegen_processor_test.cpp checks them):
///   - load: valid when xb reads, resolves and compiles the schema, the
///     generator gives the files, and the compiler builds the program.
///     invalid when one of these steps fails; the detail is the first line
///     of the error.  A compiler that runs longer than
///     toolchain::compile_time_limit seconds gives invalid, with the detail
///     "the compiler did not stop".  not_checked when a schema document of
///     the test cannot be read.  The compiler does not start for a schema
///     that is not valid.
///   - check: invalid when the validator says that the instance is not
///     valid (the generated code is not checked for such a document), also
///     when the instance is not well-formed.  Otherwise valid when the
///     program reads the instance, writes the value, reads the written text,
///     finds the two values equal, the validator accepts the output and
///     the independent XML comparison agrees. A difference gives the first
///     differing path. Other failures identify the step that failed.
///     "the program did not stop" (more than toolchain::run_time_limit
///     seconds), the first line of the standard error of the program, "the
///     program failed with status <n>" (no message), or "the validator
///     rejects the written document: <line of the validator>".
///     not_checked when the file of the instance cannot be read.
///   - The loaded schema holds the temporary directory.  The destructor of
///     the loaded schema removes it.  load removes the directory in each
///     path that does not give a schema, and leaves no directory for a
///     schema that is not valid.
///   - load and check do not throw.
///   - load and check from several threads: the processor has no shared
///     mutable state.  Each load has its own schema set, its own grammar and
///     its own directory.

#include "processor.hpp"
#include "toolchain.hpp"
#include "xb_configuration.hpp"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace xb::xsts {

  /// The configuration of the run of the generated code: the configuration
  /// of xb, and only the tests that expect valid.  Generated code exists only
  /// for a schema that loads, and the program reads only an instance that
  /// the validator accepts.  A test that expects invalid is thus not
  /// evidence for the generated code (selection.hpp skips it).
  configuration
  codegen_configuration();

  class codegen_processor final : public processor {
  public:
    explicit codegen_processor(toolchain tools) : tools_(std::move(tools)) {}

    load_outcome
    load(const std::vector<std::filesystem::path>& documents) const override;

  private:
    toolchain tools_;
  };

} // namespace xb::xsts
