#include "subprocess.hpp"

#include "suite/file_io.hpp"

#include <stdlib.h>
#include <sys/wait.h>

#include <cstdlib>
#include <stdexcept>
#include <system_error>

namespace xb::xsts {

  namespace fs = std::filesystem;

  std::string
  shell_quote(const std::string& text) {
    std::string quoted = "'";
    for (const char c : text) {
      if (c == '\'') {
        quoted += "'\\''";
      } else {
        quoted += c;
      }
    }
    return quoted + "'";
  }

  std::string
  command_line(const std::vector<std::string>& words) {
    std::string line;
    for (const auto& word : words)
      line += (line.empty() ? "" : " ") + shell_quote(word);
    return line;
  }

  std::string
  limited_command(int seconds, const std::vector<std::string>& words) {
    return "timeout " + std::to_string(seconds) + " " + command_line(words);
  }

  int
  run_command(const std::string& command) {
    const int raw = std::system(command.c_str());
    // The raw value -1 (POSIX: the system call cannot create the shell) is
    // neither an exit nor a signal, so it gives -1.
    if (WIFEXITED(raw)) {
      return WEXITSTATUS(raw);
    } else if (WIFSIGNALED(raw)) {
      return 128 + WTERMSIG(raw);
    } else {
      return -1;
    }
  }

  int
  run_captured(int seconds, const std::vector<std::string>& words,
               const fs::path& stdout_path, const fs::path& stderr_path) {
    return run_command(limited_command(seconds, words) + " > " +
                       shell_quote(stdout_path.string()) + " 2> " +
                       shell_quote(stderr_path.string()));
  }

  std::string
  read_text_or_empty(const fs::path& path) {
    try {
      return suite::read_file(path);
    } catch (const suite::unreadable_file&) { return ""; }
  }

  temporary_directory::temporary_directory() {
    auto pattern = (fs::temp_directory_path() /
                    (std::string(temporary_directory_prefix) + "XXXXXX"))
                       .string();
    if (mkdtemp(pattern.data()) != nullptr) {
      path_ = pattern;
    } else {
      throw std::runtime_error("cannot create a temporary directory in " +
                               fs::temp_directory_path().string());
    }
  }

  temporary_directory::~temporary_directory() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }

} // namespace xb::xsts
