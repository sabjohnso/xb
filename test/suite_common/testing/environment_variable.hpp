#pragma once
/// @file
/// Sets an environment variable for the life of the object, and puts back the
/// old value (or removes the variable) in the destructor.  A test of a path
/// that depends on the environment uses it, for example TMPDIR.
///
/// The object changes the environment of the whole process.  Each unit test
/// executable is one ctest entry and runs its test cases one after the
/// other, so ctest -j does not run two tests in one process, and the change
/// does not reach other ctest entries (each has its own process).  A user of
/// this class must not run, or leave running, another thread of the process
/// while the object lives: setenv is not safe against a concurrent getenv.
/// RUN_SERIAL is therefore not needed.

#include <stdlib.h>

#include <optional>
#include <string>

namespace xb::suite::testing {

  class environment_variable {
  public:
    environment_variable(std::string name, const std::string& value)
        : name_(std::move(name)) {
      const char* old = std::getenv(name_.c_str());
      if (old != nullptr) old_ = std::string(old);
      setenv(name_.c_str(), value.c_str(), 1);
    }

    environment_variable(const environment_variable&) = delete;
    environment_variable&
    operator=(const environment_variable&) = delete;

    ~environment_variable() {
      if (old_) {
        setenv(name_.c_str(), old_->c_str(), 1);
      } else {
        unsetenv(name_.c_str());
      }
    }

  private:
    std::string name_;
    std::optional<std::string> old_;
  };

} // namespace xb::suite::testing
