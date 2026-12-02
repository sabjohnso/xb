#include "feature_log.hpp"

#include "feature_log_testing.hpp"

#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <utility>

namespace xb::feature_log {

  namespace {

    namespace fs = std::filesystem;

    constexpr std::string_view xsd_namespace =
        "http://www.w3.org/2001/XMLSchema";
    constexpr std::string_view rng_namespace =
        "http://relaxng.org/ns/structure/1.0";

    // The state of the log: the directory that XB_FEATURE_LOG names. The
    // flag `enabled` lets a program without the variable skip the mutex.
    struct state {
      std::mutex mutex;
      std::string directory;
      std::atomic<bool> enabled{false};
    };

    void
    load(state& s) {
      const char* value = std::getenv("XB_FEATURE_LOG");
      const std::lock_guard<std::mutex> lock(s.mutex);
      s.directory = value != nullptr ? value : "";
      s.enabled = !s.directory.empty();
    }

    // The first call reads the variable.
    state&
    current() {
      static state s;
      static const bool loaded = (load(s), true);
      static_cast<void>(loaded);
      return s;
    }

    // The state of a file name, seen from the text that the log wants there.
    enum class slot { missing, same_text, other_text };

    // One call of file_size gives the state. A file that does not exist is
    // missing. Any other error, or a file of another size, means another
    // text. The function reads the file only when the size is the size of
    // the text.
    slot
    slot_of(const fs::path& path, std::string_view text) {
      std::error_code ec;
      const auto size = fs::file_size(path, ec);
      slot result = slot::other_text;
      if (ec == std::errc::no_such_file_or_directory) {
        result = slot::missing;
      } else if (!ec && size == text.size()) {
        std::ifstream in(path, std::ios::binary);
        const std::string content{std::istreambuf_iterator<char>(in),
                                  std::istreambuf_iterator<char>()};
        if (content == text) result = slot::same_text;
      }
      return result;
    }

    // The hook of the tests (feature_log_testing.hpp).
    before_publish_hook&
    hook() {
      static before_publish_hook value;
      return value;
    }

    // A name for a temporary file: no other process or call has it.
    std::string
    temporary_name() {
      static std::atomic<unsigned long> counter{0};
      return ".tmp-" + std::to_string(::getpid()) + "-" +
             std::to_string(counter++);
    }

    // Writes `text` into the temporary file, and links it to `target`. The
    // link is atomic, and it fails when `target` exists. The function
    // removes the temporary file.
    bool
    publish(const fs::path& temporary, const fs::path& target,
            std::string_view text) {
      bool linked = false;
      std::error_code ec;
      {
        std::ofstream out(temporary, std::ios::binary);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (out) {
          fs::create_hard_link(temporary, target, ec);
          linked = !ec;
        }
      }
      fs::remove(temporary, ec);
      return linked;
    }

    // The name of attempt number `attempt`: the name, then "name-1", ...
    fs::path
    candidate(const fs::path& directory, std::string_view name,
              std::string_view extension, int attempt) {
      std::string file(name);
      if (attempt > 0) file += "-" + std::to_string(attempt);
      file += extension;
      return directory / file;
    }

    // The result of an attempt to get the file of one name for a text.
    enum class claim {
      written, // The function created the file.
      present, // The file holds the text.
      taken,   // The file holds another text: try the next name.
      failed   // The function could not write the file.
    };

    // The state of the name after the link step failed. Another process
    // can have written the text, or another text, in the meantime.
    claim
    claim_after_failed_publish(const fs::path& target, std::string_view text) {
      const slot found = slot_of(target, text);
      claim result = claim::failed;
      if (found == slot::same_text)
        result = claim::present;
      else if (found == slot::other_text)
        result = claim::taken;
      return result;
    }

    // Gets the file `target` for `text`: it finds the file, or it writes
    // the file with a temporary name in `directory`.
    claim
    try_claim(const fs::path& directory, const fs::path& target,
              std::string_view text) {
      const slot found = slot_of(target, text);
      claim result = claim::taken;
      if (found == slot::missing) {
        if (hook()) hook()(target.string());
        result = publish(directory / temporary_name(), target, text)
                     ? claim::written
                     : claim_after_failed_publish(target, text);
      } else if (found == slot::same_text) {
        result = claim::present;
      }
      return result;
    }

    write_result
    to_write_result(claim c) {
      write_result result = write_result::failed;
      if (c == claim::written)
        result = write_result::written;
      else if (c == claim::present)
        result = write_result::present;
      return result;
    }

    write_result
    write_text_unguarded(const std::string& directory_name,
                         std::string_view text, std::string_view extension,
                         std::string_view name) {
      const fs::path directory(directory_name);
      std::error_code ec;
      fs::create_directories(directory, ec);
      // The first name whose file is not taken by another text.
      claim outcome = claim::taken;
      for (int attempt = 0;
           attempt < max_name_attempts && outcome == claim::taken; ++attempt)
        outcome = try_claim(
            directory, candidate(directory, name, extension, attempt), text);
      return to_write_result(outcome);
    }

    void
    write_file(std::string_view text, const std::string& extension) {
      state& s = current();
      if (s.enabled) {
        // The copies of strings can fail to allocate memory. The record
        // functions are noexcept, so the log ignores such a failure.
        try {
          std::string directory;
          {
            const std::lock_guard<std::mutex> lock(s.mutex);
            directory = s.directory;
          }
          write_text(directory, text, extension, hash_name(text));
        } catch (...) {}
      }
    }

  } // namespace

  std::string
  hash_name(std::string_view text) {
    // FNV-1a, 64 bits.
    std::uint64_t hash = 14695981039346656037ULL;
    for (const char c : text) {
      hash ^= static_cast<unsigned char>(c);
      hash *= 1099511628211ULL;
    }
    std::string name(16, '0');
    for (std::size_t i = 16; i > 0; --i) {
      name[i - 1] = "0123456789abcdef"[hash & 0xF];
      hash >>= 4;
    }
    return name;
  }

  write_result
  write_text(const std::string& directory, std::string_view text,
             std::string_view extension, std::string_view name) noexcept {
    // The file system calls use error codes. The guard is for a failure to
    // allocate memory: the contract of the log is that it never throws.
    try {
      return write_text_unguarded(directory, text, extension, name);
    } catch (...) { return write_result::failed; }
  }

  void
  record_xml(std::string_view text, const qname& root) noexcept {
    if (root.namespace_uri() == xsd_namespace)
      write_file(text, ".xsd");
    else if (root.namespace_uri() == rng_namespace)
      write_file(text, ".rng");
  }

  void
  record_dtd(std::string_view text) noexcept {
    write_file(text, ".dtd");
  }

  void
  record_compact(std::string_view text) noexcept {
    write_file(text, ".rnc");
  }

  void
  reload_from_environment() noexcept {
    load(current());
  }

  before_publish_hook
  set_before_publish_hook(before_publish_hook value) {
    std::swap(hook(), value);
    return value;
  }

} // namespace xb::feature_log
