#pragma once

#include "../suite_common/testing/scratch_directory.hpp"

#include <cstdlib>
#include <filesystem>
#include <string>

#define XB_STRINGIFY_HELPER(x) #x
#define XB_STRINGIFY(x) XB_STRINGIFY_HELPER(x)

namespace xb::integration {

  // TMPDIR can contain spaces and shell metacharacters.
  inline std::string
  shell_path(const std::filesystem::path& path) {
    std::string word = "'";
    for (char c : path.string()) {
      if (c == '\'')
        word += "'\\''";
      else
        word += c;
    }
    return word + "'";
  }

  // Keep all generated inputs and the executable in one private directory
  // until the last compiler or test process has returned.
  class compilation {
  public:
    const std::filesystem::path&
    directory() const {
      return scratch_.path();
    }

    void
    add_source(const std::string& filename) {
      sources_ += " " + shell_path(directory() / filename);
    }

    std::string
    syntax_command() const {
      return "c++ -std=c++20 -fsyntax-only " + inputs() + " 2>&1";
    }

    std::string
    build_command() const {
      std::string cmd = "c++ -std=c++20 ";
      if (XB_SANITIZERS) cmd += "-fsanitize=undefined -fsanitize=address ";
      return cmd + "-o " + executable() + " " + inputs() + sources_ + " " +
             shell_path(XB_STRINGIFY(XB_LIB_FILE)) + " -lexpat 2>&1";
    }

    std::string
    check_command() const {
      return sources_.empty() ? syntax_command() : build_command();
    }

    int
    run() const {
      return std::system(executable().c_str());
    }

  private:
    std::string
    inputs() const {
      return "-I" + shell_path(directory()) + " -I" +
             shell_path(XB_STRINGIFY(XB_INCLUDE_DIR)) + " " +
             shell_path(directory() / "main.cpp");
    }

    std::string
    executable() const {
      return shell_path(directory() / "test_exe");
    }

    suite::testing::scratch_directory scratch_;
    std::string sources_;
  };

} // namespace xb::integration
