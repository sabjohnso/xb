#pragma once
/// @file
/// The programs and the settings that build the generated code (the library
/// xb_xsts_codegen).  The library does not choose the compiler: the
/// executable gives the toolchain (codegen_toolchain.hpp gives the one of
/// the CMake build).
///
/// Laws (unit/toolchain_test.cpp checks them):
///   - compile_command is one command line.  It runs the compiler under
///     "timeout <compile_time_limit>", with these words in this order: the
///     compiler, "-std=<language_standard>", "-O0", the extra flags, the
///     include directory of the program, the include directory of xb, "-o"
///     and "<directory>/program", "<directory>/main.cpp", the library file
///     of xb, and the link libraries.  Each word is quoted
///     (subprocess.hpp).  The output of the compiler goes to
///     "<directory>/compile.log".
///   - A toolchain with other values for the standard and for the link
///     libraries gives another command line, and nothing else changes.

#include <filesystem>
#include <string>
#include <vector>

namespace xb::xsts {

  /// The programs that build the generated code.
  struct toolchain {
    std::string compiler;               ///< C++ compiler command.
    std::filesystem::path include_dir;  ///< The headers of xb.
    std::filesystem::path library_file; ///< The static library of xb.
    /// The language standard of the library, as the compiler names it
    /// (for example "c++20"): the generated code is built in the same one.
    std::string language_standard = "c++20";
    /// The libraries that the library of xb needs (files or "-l" words),
    /// in link order.
    std::vector<std::string> link_libraries;
    std::vector<std::string> extra_flags; ///< Flags for the compiler.
    /// Limits in seconds.  A compiler that does not stop, or a generated
    /// program that loops, gives invalid and not a stuck run.
    int compile_time_limit = 900;
    int run_time_limit = 60;
  };

  /// The command that builds the program in `directory` (main.cpp and the
  /// generated headers) to `directory/program`, and writes the output of
  /// the compiler to `directory/compile.log`.  Each word is quoted.
  std::string
  compile_command(const toolchain& tools,
                  const std::filesystem::path& directory);

} // namespace xb::xsts
