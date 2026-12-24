# Installation

## Requirements

### Required

- **C++20 compiler** — GCC 12+ or Clang 16+
- **CMake 3.21+**
- **Ninja** build system
- **Expat** XML parser library

### Optional

- **libcurl** — enables HTTP client transport for WSDL services and MTOM
- **OpenSSL** — enables WS-Security cryptographic operations (password digest,
  HMAC, X.509)
- **POSIX sockets** (Linux, macOS) — enables the built-in HTTP listener for
  hosting SOAP services (automatically detected, no extra install needed)

## Building from Source

### 1. Clone the repository

```sh
git clone https://github.com/sabjohnso/xb.git
cd xb
```

### 2. Configure

From the repository root, configure a multi-configuration build with
CMake 3.21 or later. To select a compiler, append
`-DCMAKE_CXX_COMPILER=clang++` on the first configure.

```sh
cmake -S . -B build -G "Ninja Multi-Config"
```

The repository also provides a `ci` preset. Its version 6 preset file
requires CMake 3.25 or later. If you use `cmake --preset ci`, replace
`build` with `build-ci` in steps 3 through 5. For local compiler presets,
create a `CMakeUserPresets.json` that inherits from the hidden `multi`
preset and sets a separate `binaryDir` for each compiler.

!!! warning "Compiler restrictions"
    - Do not use GCC with `RelWithDebInfo` (sanitizers are broken).
    - Do not use Clang 15 with `RelWithDebInfo`.
    - Clang 11 is not supported.

### 3. Build

```sh
cmake --build build --config Release
```

### 4. Test

```sh
ctest --test-dir build -C Release --output-on-failure
```

### 5. Install

```sh
cmake --install build --config Release --prefix /usr/local
```

## Using xb in Your Project

xb can be consumed either as an installed package or as a CMake subproject.

### As an Installed Package

After running `cmake --install` (step 5 above), use `find_package`:

```cmake
find_package(xb REQUIRED)
target_link_libraries(my_target PRIVATE xb::library)
```

### As a CMake Subproject

Add xb to your source tree (e.g., as a git submodule or via FetchContent)
and include it with `add_subdirectory`:

```cmake
add_subdirectory(third_party/xb)
target_link_libraries(my_target PRIVATE xb::library)
```

Or using FetchContent:

```cmake
include(FetchContent)
FetchContent_Declare(xb
  GIT_REPOSITORY https://github.com/sabjohnso/xb.git
  GIT_TAG        v0.18.0)
FetchContent_MakeAvailable(xb)

target_link_libraries(my_target PRIVATE xb::library)
```

When used as a subproject, xb's tests and examples are automatically
disabled (they only build when xb is the top-level project).

### Library Targets

Both approaches expose the same targets:

- **`xb::library`** — the full static library including parsers, code generation,
  schema conversion, XML I/O, SOAP/WSDL, and all runtime functionality.
- **`xb::header`** — an interface (header-only) library that provides only
  the type definitions (`xb::decimal`, `xb::date`, `xb::qname`,
  `any_element`, etc.) without compiled implementations. Primarily useful for
  targets that consume generated code and only need the xb value types, not
  the parsing or code generation machinery.

See [CMake Integration](cmake-integration.md) for code generation integration.
