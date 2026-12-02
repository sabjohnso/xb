#pragma once
/// @file
/// Runs a program of the system for the codegen processor, and makes the
/// temporary directory that holds its files (the library xb_xsts_codegen).
///
/// Laws (unit/subprocess_test.cpp checks them):
///   - shell_quote(text) is one word for the shell, with the value `text`,
///     for each text: the shell gives back exactly `text` to a program.
///     Quote, space, dollar, backquote, backslash, glob and line feed
///     characters in `text` do not change it.
///   - command_line(words) is the words, each one quoted and separated by
///     a space.  A program that gets the line as its words sees the same
///     words, in the same order, for each vector of words.
///   - limited_command(seconds, words) is the command_line of the words
///     under "timeout <seconds>".  run_command of it gives exit_timeout
///     when the program does not end in the time.
///   - run_command gives the exit code of the shell, 128 plus the signal
///     number when a signal ended the shell, and a code that is not 0 when
///     the shell did not start: -1 (POSIX), or 127 (the glibc of the test
///     machine reports a shell that it cannot start as the exit code 127).
///   - run_captured(seconds, words, out, err) gives the code of
///     run_command(limited_command(seconds, words)), and the program writes
///     exactly its standard output to `out` and its standard error to `err`,
///     for each text, also when the paths hold a space or a quote.
///   - A temporary_directory is a new empty directory in the temporary
///     directory of the system.  Its destructor removes it with its
///     contents.  Two objects have two different directories.
///   - read_text_or_empty gives the text of a file, and "" when the file
///     cannot be read.

#include <filesystem>
#include <string>
#include <vector>

namespace xb::xsts {

  /// The exit code of the command "timeout" when the program did not end.
  inline constexpr int exit_timeout = 124;

  std::string
  shell_quote(const std::string& text);

  std::string
  command_line(const std::vector<std::string>& words);

  std::string
  limited_command(int seconds, const std::vector<std::string>& words);

  int
  run_command(const std::string& command);

  /// Runs the program `words` (the first word is the program) under the
  /// time limit `seconds`, with its standard output in the file
  /// `stdout_path` and its standard error in the file `stderr_path`.  Gives
  /// the code of run_command.
  int
  run_captured(int seconds, const std::vector<std::string>& words,
               const std::filesystem::path& stdout_path,
               const std::filesystem::path& stderr_path);

  std::string
  read_text_or_empty(const std::filesystem::path& path);

  class temporary_directory {
  public:
    /// Throws std::runtime_error when the system cannot make the directory.
    temporary_directory();

    temporary_directory(const temporary_directory&) = delete;
    temporary_directory&
    operator=(const temporary_directory&) = delete;

    ~temporary_directory();

    const std::filesystem::path&
    path() const {
      return path_;
    }

  private:
    std::filesystem::path path_;
  };

  /// The prefix of the names of the temporary directories.
  inline constexpr const char* temporary_directory_prefix = "xb_xsts_codegen_";

} // namespace xb::xsts
