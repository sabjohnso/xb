#pragma once
// A generator of the words of a command line, for the tests of the shell
// quoting (subprocess_test.cpp, toolchain_test.cpp).

#include <rapidcheck.h>

#include <string>

namespace xb::xsts::testing {

  // Text without a NUL byte (a program argument cannot hold one) and
  // without a line feed at the end (the output file keeps it).
  inline rc::Gen<std::string>
  gen_word() {
    return rc::gen::exec([] {
      std::string word;
      const auto length = *rc::gen::inRange(0, 12);
      for (int i = 0; i < length; ++i)
        word += *rc::gen::element<char>('a', '\'', '"', ' ', '$', '`', '\\',
                                        '*', '?', ';', '&', '|', '\n', '#', '(',
                                        '!', '~', '\t', '-');
      return word;
    });
  }

} // namespace xb::xsts::testing
