#pragma once

#include <functional>
#include <string>
#include <string_view>

namespace xb::feature_log {

  /// The test seam of the feature log. Only the tests of the log include
  /// this header. The functions stay in the library, because the state of
  /// the log is private to feature_log.cpp.

  /// Reads XB_FEATURE_LOG again. A program does not need this function:
  /// the log reads the variable at its first use. The tests of the log use
  /// it after they change the variable.
  void
  reload_from_environment() noexcept;

  /// The result of write_text.
  enum class write_result {
    written, ///< The function created a file.
    present, ///< A file with the same text was already there.
    failed   ///< The function could not write the text.
  };

  /// The number of names that write_text tries for one text: the name and
  /// the names with the suffixes "-1" to "-999". When the file of each of
  /// these names holds another text, write_text fails.
  constexpr int max_name_attempts = 1000;

  /// The 16 hexadecimal digits of the FNV-1a (64 bit) hash of `text`.
  std::string
  hash_name(std::string_view text);

  /// Writes `text` into `directory` as the file `name` + `extension`.
  /// If that file holds another text, it tries `name`-1, `name`-2 and so
  /// on. The tests inject a name to make a collision.
  write_result
  write_text(const std::string& directory, std::string_view text,
             std::string_view extension, std::string_view name) noexcept;

  /// A function that write_text calls with the path of a file, after it
  /// found that the file does not exist and before it creates the file.
  /// The tests use it to play the part of another process that acts in
  /// that moment. An empty function means no hook.
  using before_publish_hook = std::function<void(const std::string& path)>;

  /// Sets the hook, and returns the hook that was set before. The caller
  /// must call it when no other thread writes.
  before_publish_hook
  set_before_publish_hook(before_publish_hook hook);

} // namespace xb::feature_log
