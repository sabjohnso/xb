# Quick Start

This guide walks you through generating C++ types from an XSD schema in under
five minutes.

## 1. Write an XSD Schema

Create a file `addressbook.xsd`:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
           targetNamespace="http://example.com/addressbook"
           xmlns:ab="http://example.com/addressbook"
           elementFormDefault="qualified">

  <xs:complexType name="Address">
    <xs:sequence>
      <xs:element name="street" type="xs:string"/>
      <xs:element name="city"   type="xs:string"/>
      <xs:element name="zip"    type="xs:string"/>
    </xs:sequence>
  </xs:complexType>

  <xs:complexType name="Person">
    <xs:sequence>
      <xs:element name="name"    type="xs:string"/>
      <xs:element name="email"   type="xs:string" minOccurs="0"/>
      <xs:element name="address" type="ab:Address"/>
    </xs:sequence>
  </xs:complexType>

  <xs:element name="addressbook">
    <xs:complexType>
      <xs:sequence>
        <xs:element name="person" type="ab:Person"
                    maxOccurs="unbounded"/>
      </xs:sequence>
    </xs:complexType>
  </xs:element>
</xs:schema>
```

## 2. Generate C++ Code

### Using the CLI

```sh
xb generate --header-only -o gen/ addressbook.xsd
```

The generated `gen/addressbook.hpp` defines `address`, `person`, and
`addressbook_type` in the `addressbook` namespace. The free functions
`read_addressbook_type` and `write_addressbook_type` handle the root
element's contents.

### Using CMake

To generate the header as part of the build, save this as `CMakeLists.txt`
beside the schema. This uses an installed copy of xb and runs the generator
automatically.

```cmake
cmake_minimum_required(VERSION 3.21)
project(contacts LANGUAGES CXX)
find_package(xb REQUIRED)

xb_add_library(
  TARGET addressbook_types
  SCHEMAS ${CMAKE_CURRENT_SOURCE_DIR}/addressbook.xsd
  MODE HEADER_ONLY)

add_executable(my_app main.cpp)
target_compile_features(my_app PRIVATE cxx_std_20)
target_link_libraries(my_app PRIVATE addressbook_types)
```

## 3. Use the Generated Types

Save this as `main.cpp`. The reader takes XML text. Advance it to the root
element before calling the generated function. When writing, supply the
root element and its namespace around the generated content.

```cpp
#include <addressbook.hpp>
#include <xb/expat_reader.hpp>
#include <xb/ostream_writer.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

int main() {
    // Read an XML document
    std::ifstream input("contacts.xml");
    if (!input) return 1;
    std::string xml{std::istreambuf_iterator<char>(input), {}};
    xb::expat_reader reader(xml);
    reader.read();
    auto book = addressbook::read_addressbook_type(reader);

    // Access typed fields
    for (const auto& person : book.person_) {
        std::cout << person.name << "\n";
        std::cout << "  " << person.address_.city << "\n";
        if (person.email) {
            std::cout << "  " << *person.email << "\n";
        }
    }

    // Write back to XML
    std::ofstream output("output.xml");
    if (!output) return 1;
    xb::ostream_writer writer(output);
    const std::string ns = "http://example.com/addressbook";
    writer.start_element(xb::qname{ns, "addressbook"});
    writer.namespace_declaration("", ns);
    addressbook::write_addressbook_type(book, writer);
    writer.end_element();
}
```

## 4. Build and Run

With the CMake project above, run these commands from the schema directory.
The first command creates a sample input file.

```sh
xb sample-doc --element addressbook addressbook.xsd > contacts.xml
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/my_app
xb validate --schema addressbook.xsd output.xml
```

The program prints the person's name and city and writes the address book
to `output.xml`. The final command checks the output against the schema.

## What's Next?

- [CMake Integration](cmake-integration.md) — `xb_add_library` and
  `xb_generate_cpp` in detail
- [Type Mapping](../guides/type-mapping.md) — customize how XSD types map to
  C++ types
- [Naming Styles](../guides/naming-styles.md) — control type, field, and enum
  naming conventions
- [Binary Encoding](../binary-encoding/overview.md) — generate zero-copy
  binary types from BES
