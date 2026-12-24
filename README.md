# xb

XML databinding for C++20 — serialization, deserialization, and C++ code
generation from [XML Schema 1.1](https://www.w3.org/TR/xmlschema11-1/)
definitions, with full WSDL and SOAP support.

## Overview

xb generates C++ types and serialization code from XML Schema definitions,
providing a type-safe interface for reading and writing XML documents. It is
an alternative to
[Code Synthesis XSD](https://www.codesynthesis.com/products/xsd/) with
different design decisions:

- **`std::variant` for XSD choice groups** instead of pointer-based
  discriminated unions — gives value semantics and compile-time
  exhaustiveness checking via `std::visit`.
- **Low-latency friendly types** — value types, minimal heap allocations,
  cache-friendly layouts.
- **Configurable type mapping** — all XSD-to-C++ type mappings can be
  overridden via an XML configuration document. Standards-conformant defaults
  map `xs:decimal` to `xb::decimal` (exact, arbitrary-precision) and
  `xs:integer` to `xb::integer`.

## Features

### Schema Support

- **XML Schema 1.1** — full parser with code generation to C++ structs,
  enums, and serialization routines
- **RELAX NG** — XML and Compact Syntax (.rnc) parsers with translation to
  XSD
- **DTD** — parser with translation to XSD
- **Schematron** — constraint parser with XSD overlay support
- **XPath** — expression parsing and evaluation

### Document Validation

- **`xb validate`** — validates XML documents against XSD, RELAX NG or DTD
  schemas from the command line. The exit status is 5 for an invalid
  document.
- **`xb::validation`** — an optional validator. `grammar::compile` compiles
  a `schema_set` one time. A `validating_reader` wraps any `xml_reader`, so
  a generated reader can read a document and validate it in the same pass.
  A program that does not use the validator has no added cost.

```cpp
#include <xb/expat_reader.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/validating_reader.hpp>
#include <xb/validation/validator.hpp>

const auto grammar = xb::validation::grammar::compile(schemas);
xb::validation::collect_errors errors;
xb::validation::validator validator(grammar, errors);
xb::expat_reader inner(xml);
xb::validation::validating_reader reader(inner, validator);
reader.read();                         // move to the root element
const auto order = read_order(reader); // the generated read function
reader.read();                         // give the end of the document
// errors.errors() holds the errors of the document.
```

See [Document Validation](docs/guides/validation.md) for the details and
the limits, and [CHANGELOG.md](CHANGELOG.md) for the changes of each
version.

### Web Services

- **WSDL 1.1 and 2.0** — parsing, resolution to a version-independent
  service IR, and code generation of client stubs and server skeletons
- **SOAP 1.1 and 1.2** — envelope, header, and fault
  serialization/deserialization
- **WS-Addressing** — message addressing properties, endpoint references,
  correlation
- **WS-Security** — username tokens, X.509 tokens, cryptographic operations
  (requires OpenSSL)
- **MTOM/XOP** — binary-optimized XML packaging with MIME multipart support
- **HTTP transport** — libcurl-based transport with TLS, client certificates,
  timeouts, and redirect handling (requires libcurl)

### Binary Encoding (BES)

xb includes a declarative Binary Encoding Specification (BES) format for
mapping XSD data types to wire-level binary layouts. BES targets
high-performance use cases — market data feeds, binary protocols, and
low-latency messaging — where direct buffer access matters more than XML
serialization.

A BES document (`*.bes.xml`, validated by `schema/xb-encoding.xsd`) describes:

- **Field layouts** — width in bits, byte order, bit order, alignment, padding
- **Primitive encodings** — unsigned, two's complement, BCD, IEEE 754,
  fixed-point, ASCII, UTF-8/UTF-16, epoch timestamps, bitsets, and more
- **Protocol framing** — named frame layers (Ethernet, IPv4, UDP, etc.)
  composed into frame stacks for multi-layer protocol parsing
- **Message definitions** — application messages with discriminant-based
  dispatch, repeating groups, choices, computed fields, and conditional
  presence
- **Selector matching** — CSS-like specificity rules (qname, path, type,
  namespace) for binding encoding rules to XSD components
- **Import cascading** — BES documents can import and override other BES
  documents

#### Generated Types

For each BES message, xb generates three C++ classes:

- **`_view`** — a `constexpr` read-only view over a `std::span<const std::byte>`
  buffer, with zero-copy field accessors that handle byte-swapping and bit
  extraction inline
- **`_mutable_view`** — a mutable view with setters for in-place field
  modification
- **`_owned`** — a self-contained type that manages its own buffer, with an
  aggregate constructor and conversion to view types

For frame stacks, xb generates frame parsers that peel protocol headers and
dispatch to the correct message type based on discriminant fields.

#### BES-Only Workflow

BES files can be used without a separate XSD schema. xb infers XSD types from
field properties (width, encoding) and generates a synthetic schema
internally. This is useful when the binary format *is* the specification.

```sh
# Generate binary types from a BES file alone
xb generate --encoding protocol.bes.xml --output-dir out/ --binary-only

# Generate an XSD schema from a BES file
xb generate-xsd --encoding protocol.bes.xml --output protocol.xsd
```

#### Quick Start

1. Write a BES file (`heartbeat.bes.xml`):

```xml
<encoding xmlns="http://xb.dev/encoding"
          target-namespace="http://example.com/hello">
  <defaults byte-order="big-endian"/>

  <message name="Heartbeat" type="Heartbeat" discriminant-value="0x01">
    <wire-field name="msg_type" bits="8"/>
    <field name="sequence"     bits="32"/>
    <field name="timestamp_ns" bits="64" encoding="unsigned"/>
  </message>
</encoding>
```

2. Add a CMake target using `xb_add_library`:

```cmake
xb_add_library(
  TARGET hello_types
  ENCODING ${CMAKE_CURRENT_SOURCE_DIR}/heartbeat.bes.xml
  MODE HEADER_ONLY
  BINARY_ONLY)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE hello_types)
```

3. Use the generated types in C++:

```cpp
#include <wire_types.hpp>

using namespace hello;

int main() {
  // Aggregate constructor auto-sets the wire-field msg_type
  Heartbeat_owned hb(42, 1'700'000'000'000'000'000ULL);

  // Zero-copy read-only view over the buffer
  Heartbeat_view view(hb.buffer());

  view.msg_type();     // 0x01 (from discriminant-value)
  view.sequence();     // 42
  view.timestamp_ns(); // 1700000000000000000
}
```

See `examples/bes-hello/` for the complete working example.

#### Example: Generated Code

Given a BES message definition:

```xml
<encoding xmlns="http://xb.dev/encoding"
          target-namespace="http://example.com/protocol">
  <defaults byte-order="big-endian"/>

  <message name="AddOrder" discriminant-value="0x41">
    <wire-field name="msg_type" bits="8"/>
    <field name="stock_locate" bits="16"/>
    <field name="tracking_number" bits="16"/>
    <field name="timestamp" bits="48" encoding="unsigned"/>
    <field name="order_ref" bits="64" encoding="unsigned"/>
    <field name="side" bits="8" encoding="ascii"/>
    <field name="shares" bits="32" encoding="unsigned"/>
    <field name="stock" bits="64" encoding="ascii"/>
    <field name="price" bits="32" encoding="unsigned"/>
  </message>
</encoding>
```

xb generates:

```cpp
class AddOrder_view {
public:
  explicit constexpr AddOrder_view(std::span<const std::byte> buf);
  static constexpr std::size_t wire_size = 36;

  constexpr auto stock_locate() const -> std::uint16_t;
  constexpr auto tracking_number() const -> std::uint16_t;
  constexpr auto timestamp() const -> std::uint64_t;
  constexpr auto order_ref() const -> std::uint64_t;
  constexpr auto side() const -> char;
  constexpr auto shares() const -> std::uint32_t;
  constexpr auto stock() const -> std::string_view;
  constexpr auto price() const -> std::uint32_t;
};
```

#### Validation Levels

View types accept a template parameter controlling how much validation is
performed at construction time:

```cpp
// full (default): validates buffer size + discriminant + field constraints
AddOrder_view<xb::wire::validation_level::full> view(buf);

// structural: validates buffer size only (no discriminant check)
AddOrder_view<xb::wire::validation_level::structural> view(buf);

// discriminant: no validation — fastest, trust the caller
AddOrder_view<xb::wire::validation_level::discriminant> view(buf);
```

Use `full` for untrusted input, `discriminant` for hot-path decoding when
the buffer is known-good. See `examples/bes-market-data/` for a working
example.

#### CMake Integration

xb provides two CMake functions for BES code generation:

**`xb_add_library`** (recommended) — generates types and links the xb
runtime in one call:

```cmake
xb_add_library(
  TARGET my_types
  ENCODING ${CMAKE_CURRENT_SOURCE_DIR}/my_protocol.bes.xml
  MODE HEADER_ONLY
  BINARY_ONLY)

# Just link — includes and runtime are propagated transitively
target_link_libraries(my_app PRIVATE my_types)
```

**`xb_generate_cpp`** — lower-level, for when you need more control:

```cmake
xb_generate_cpp(
  TARGET my_types
  ENCODING ${CMAKE_CURRENT_SOURCE_DIR}/my_protocol.bes.xml
  OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/gen
  MODE HEADER_ONLY
  BINARY_ONLY
  VALIDATION_LEVEL full
  XSD_OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/my_protocol.xsd)

target_link_libraries(my_app PRIVATE my_types xb::header)
```

Both functions accept `ENCODING` + `BINARY_ONLY` for BES-only mode (no
`SCHEMAS` required), or `SCHEMAS` + `ENCODING` together when the BES
overlays an existing XSD schema.

#### BES Examples

Three progressive examples are provided in `examples/`:

| Example | Demonstrates |
|---------|-------------|
| `examples/bes-hello/` | Minimal single-message BES — owned construction, view readback, wire_size |
| `examples/bes-market-data/` | Multiple message types, discriminant dispatch, designated initializers, validation levels |
| `examples/bes-protocol-stack/` | Multi-layer protocol headers (Ethernet/IPv4/UDP), zero-copy layer-by-layer parsing |
| `examples/bes-variable-length/` | Length-prefixed message stream with different-sized messages, stream parsing |

Build them with `cmake -Dxb_BUILD_EXAMPLES=ON` (on by default for
top-level builds).

### Built-in XSD Types

Arbitrary-precision `xb::decimal` and `xb::integer`, plus `xb::duration`,
`xb::date`, `xb::time`, `xb::date_time`, `xb::qname`, and all bounded
numeric types mapped to fixed-width C++ types per the XSD specification.

## Requirements

- C++20 compiler (GCC 12+ or Clang 16+)
- CMake 3.21+
- Ninja build system
- [Expat](https://libexpat.github.io/) XML parser

Optional:

- libcurl — enables HTTP transport and MTOM
- OpenSSL — enables WS-Security cryptographic operations
- [RE2](https://github.com/google/re2) — the default engine for pattern
  facets. Without a system RE2, the build uses pinned sources
  (`-Dxb_FETCH_RE2=OFF` turns this off).

## Building

```sh
cmake -S . -B build -G "Ninja Multi-Config"
cmake --build build --config Release
```

With CMake 3.25 or later, `cmake --preset ci` configures the CI build.
Use `build-ci` in place of `build` in subsequent commands for that preset.

## Testing

```sh
ctest --test-dir build -C Release --output-on-failure
```

Enable the FIXML, UBL and DocBook tests with
`-Dxb_BUILD_INTEGRATION_TESTS=ON`. Each compilation uses a private
subdirectory of the system temporary directory and removes it on success
or failure. To choose a different location, set `TMPDIR` to an existing
writable directory that permits execution.

### W3C XML Schema Test Suite

The optional module `test/xsts` runs the
[W3C XML Schema Test Suite](https://github.com/w3c/xsdtests) (XSTS)
through xb. It is off by default. To turn it on:

```sh
cmake -S . -B build -G "Ninja Multi-Config" -Dxb_BUILD_XSTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release -L xsts --output-on-failure
```

The configure step downloads a pinned archive of the suite and checks its
SHA-256 hash. To use a local copy, set `-Dxb_XSTS_SOURCE_DIR=<dir>`.
CTest gets one test for each contributor of the suite. Each test compares
the results with the file `test/xsts/expectations/<contributor>.txt`,
which lists the tests that xb is known to fail. A regression, an
unexpected pass and an entry for a test that did not run make the test
fail. After a change that makes xb pass or fail other tests, write the
files again and examine the diff:

```sh
cmake --build build --config Release --target xb_xsts_write_expectations
```

The same module also checks the generated code. `ctest -L xsts-codegen`
generates the code of each valid schema test, compiles and links it, and
checks the round trip of each valid instance, against the files
`test/xsts/expectations-codegen/<contributor>.txt`
(target `xb_xsts_codegen_write_expectations`). It runs the C++ compiler
one time for each schema test, so it takes much longer than the validator
run. A label is a regular expression: `-L '^xsts$'` selects only the
validator run.

The code generation driver compares input and output independently of
the generated reader. It checks expanded names, child order, attribute
presence, nil, dynamic types and mixed text. Simple values use XSD
equality, including namespace resolution and element defaults. Prefixes,
attribute order, indentation in element-only content, an explicit false
nil flag and schema location hints do not affect this comparison. The
driver reports the first differing path.

### Other conformance suites

Two more optional modules work in the same way, each with its own
expectations files and write target:

| Option                         | Suite                                       | Label             |
|--------------------------------|---------------------------------------------|-------------------|
| `-Dxb_BUILD_RELAX_NG_SUITE=ON` | RELAX NG test suite of James Clark          | `relax-ng-suite`  |
| `-Dxb_BUILD_XML_CONFORMANCE=ON`| W3C XML Conformance Test Suite (DTD support) | `xml-conformance` |

The XML suite runs against the pinned xmlts20130923 catalog. CTest passes
`--manifest test/xmlconf/entities.txt` to `xb_xmlconf_suite`. Direct runs
without this option refuse external document resources. A manifest lists
one relative file per line under the suite root. The resolver rejects
unlisted files, symlink escapes, network identifiers and cycles. Each parse
allows up to 16 levels, 256 external references and 1 MiB of external data.
These settings apply only to the test driver.

The summary counts missing or disallowed resources as unchecked. A
`syntax only` count identifies checks that fell back to well-formedness
when DTD validation was unavailable. Each requested output comparison has
its own expectation ID ending in `#output`. The reader keeps lexical names
for this comparison and uses the suite's `sun/cxml.html` conventions.
`OUTPUT3` takes precedence over `OUTPUT`. See XML 1.0 Fifth Edition
§§2.11, 3.3.3 and 5.1 for normalization, defaults and replacement text.

Run `ctest -C Release -V -R xb_xmlconf_names` in the build directory for
the name probes (XML 1.0 Fifth Edition §2.3, productions [4] and [4a]).
Expat 2.6.1 rejected all ten legal boundary samples. The optional libxml2
2.9.14 comparison preserved all ten. Both rejected all nine illegal controls.
The comparison leaves xb's parser selection unchanged.

The ordinary test build includes `ctest -C Release -L schematron-conformance`.
The [Schematron fixtures](test/schematron) exercise the overlay through
the grammar validator. The catalog links each supported element to its
ISO/IEC 19757-3:2016 section, schema and two instance documents. The title
and phase metadata are read only. The overlay applies all patterns. The
tests distinguish an unsupported expression from a failed assertion or
a triggered report.

### The specifications and the feature catalog

The specifications of the supported schema languages are the
requirements of xb. `scripts/fetch-specs.py` downloads pinned copies into
`specs/` (not tracked). `scripts/feature_catalog.py` derives
`conformance/feature-catalog.tsv` from their normative grammars and named
rules; the test `xb_feature_catalog_current` checks that the file agrees
with the texts. With `-Dxb_FEATURE_COVERAGE=ON`, the test
`xb_feature_coverage_gate` runs each test that has a label `fn:read`,
`fn:codegen`, `fn:validate` or `fn:convert`, records the schema documents
that it reads, and fails when a feature loses its last test for a
function (`conformance/feature-coverage.tsv`). The gate needs
`-Dxb_BUILD_INTEGRATION_TESTS=ON`, because the coverage file records the
features that the integration tests read.

## Installation

```sh
cmake --install build --config Release --prefix /usr/local
```

Once installed, downstream projects can use xb via CMake:

```cmake
find_package(xb REQUIRED)
target_link_libraries(my_target PRIVATE xb::header)
```

## Documentation

xb includes a full documentation site built with
[MkDocs Material](https://squidfunk.github.io/mkdocs-material/). To build
and preview it locally:

```sh
pip install mkdocs-material
cmake -S . -B build -G "Ninja Multi-Config" -Dxb_BUILD_DOCS=ON
cmake --build build --config Release --target xb_docs
```

The static site is generated in `build/docs/site/`. To launch a live
preview server with auto-reload:

```sh
cmake --build build --config Release --target xb_docs_serve
```

This serves the documentation at `http://127.0.0.1:8000/`.

## Project Layout

```
src/
  include/xb/    Public headers
  lib/           Library sources
  bin/           CLI tool sources
test/
  unit/          Unit tests
  feature/       Feature/integration tests
  xsts/          W3C XML Schema Test Suite run (optional)
examples/        BES and schema usage examples
cmake/           CMake dependency configuration
scripts/         Utility scripts
```

## License

TBD
