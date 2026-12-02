#include "toolchain.hpp"

#include "subprocess.hpp"

namespace xb::xsts {

  std::string
  compile_command(const toolchain& tools,
                  const std::filesystem::path& directory) {
    std::vector<std::string> words = {tools.compiler,
                                      "-std=" + tools.language_standard, "-O0"};
    words.insert(words.end(), tools.extra_flags.begin(),
                 tools.extra_flags.end());
    words.push_back("-I" + directory.string());
    words.push_back("-I" + tools.include_dir.string());
    words.push_back("-o");
    words.push_back((directory / "program").string());
    words.push_back((directory / "main.cpp").string());
    words.push_back(tools.library_file.string());
    words.insert(words.end(), tools.link_libraries.begin(),
                 tools.link_libraries.end());
    return limited_command(tools.compile_time_limit, words) + " > " +
           shell_quote((directory / "compile.log").string()) + " 2>&1";
  }

} // namespace xb::xsts
