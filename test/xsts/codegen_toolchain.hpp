#pragma once
/// @file
/// The toolchain of the CMake build, for the executables that run the
/// codegen processor (codegen_main.cpp and the unit test).  The target of
/// the executable gives the include directory of the generated header
/// xsts_toolchain_values.hpp; the library xb_xsts_codegen does not know the
/// compiler.
///
/// test/xsts/CMakeLists.txt writes that header for each configuration.  It
/// holds the compiler, the include directory of xb, the library file of xb,
/// the language standard of xb (xb_CXX_STANDARD, as the compiler names it,
/// for example "c++20") and the libraries that xb::library needs.  CMake
/// derives the libraries from the link dependencies of xb::library.

#include "toolchain.hpp"

#include "xsts_toolchain_values.hpp"

namespace xb::xsts {

  /// The toolchain that built the executable: the compiler, the include
  /// directory, the library file, the language standard and the link
  /// libraries of the CMake build.
  inline toolchain
  build_toolchain() {
    return generated_toolchain();
  }

} // namespace xb::xsts
