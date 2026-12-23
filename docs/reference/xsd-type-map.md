# XSD Type Map Reference

Complete mapping of XSD built-in types to their default C++ representations.

## String Types

| XSD Type | C++ Type | Header |
|----------|----------|--------|
| `xs:anySimpleType` | `std::string` | `<string>` |
| `xs:string` | `std::string` | `<string>` |
| `xs:normalizedString` | `std::string` | `<string>` |
| `xs:token` | `std::string` | `<string>` |
| `xs:anyURI` | `std::string` | `<string>` |
| `xs:ID` | `std::string` | `<string>` |
| `xs:IDREF` | `std::string` | `<string>` |
| `xs:Name` | `std::string` | `<string>` |
| `xs:NCName` | `std::string` | `<string>` |
| `xs:NMTOKEN` | `std::string` | `<string>` |
| `xs:language` | `std::string` | `<string>` |
| `xs:ENTITY` | `std::string` | `<string>` |

## List Types

| XSD Type | C++ Type | Header |
|----------|----------|--------|
| `xs:IDREFS` | `std::vector<std::string>` | `<vector>` `<string>` |
| `xs:NMTOKENS` | `std::vector<std::string>` | `<vector>` `<string>` |
| `xs:ENTITIES` | `std::vector<std::string>` | `<vector>` `<string>` |

## Boolean

| XSD Type | C++ Type | Header |
|----------|----------|--------|
| `xs:boolean` | `bool` | -- |

## Floating Point

| XSD Type | C++ Type | Header |
|----------|----------|--------|
| `xs:float` | `float` | -- |
| `xs:double` | `double` | -- |

## Arbitrary Precision

| XSD Type | C++ Type | Header |
|----------|----------|--------|
| `xs:decimal` | `xb::decimal` | `<xb/decimal.hpp>` |
| `xs:integer` | `xb::integer` | `<xb/integer.hpp>` |
| `xs:nonPositiveInteger` | `xb::integer` | `<xb/integer.hpp>` |
| `xs:negativeInteger` | `xb::integer` | `<xb/integer.hpp>` |
| `xs:nonNegativeInteger` | `xb::integer` | `<xb/integer.hpp>` |
| `xs:positiveInteger` | `xb::integer` | `<xb/integer.hpp>` |

## Bounded Integers

| XSD Type | C++ Type | Range | Header |
|----------|----------|-------|--------|
| `xs:long` | `int64_t` | -2^63 to 2^63-1 | `<cstdint>` |
| `xs:int` | `int32_t` | -2^31 to 2^31-1 | `<cstdint>` |
| `xs:short` | `int16_t` | -32768 to 32767 | `<cstdint>` |
| `xs:byte` | `int8_t` | -128 to 127 | `<cstdint>` |
| `xs:unsignedLong` | `uint64_t` | 0 to 2^64-1 | `<cstdint>` |
| `xs:unsignedInt` | `uint32_t` | 0 to 2^32-1 | `<cstdint>` |
| `xs:unsignedShort` | `uint16_t` | 0 to 65535 | `<cstdint>` |
| `xs:unsignedByte` | `uint8_t` | 0 to 255 | `<cstdint>` |

## Date and Time

| XSD Type | C++ Type | Header |
|----------|----------|--------|
| `xs:dateTime` | `xb::date_time` | `<xb/date_time.hpp>` |
| `xs:date` | `xb::date` | `<xb/date.hpp>` |
| `xs:time` | `xb::time` | `<xb/time.hpp>` |
| `xs:duration` | `xb::duration` | `<xb/duration.hpp>` |

## Binary

| XSD Type | C++ Type | Header |
|----------|----------|--------|
| `xs:hexBinary` | `std::vector<std::byte>` | `<vector>` `<cstddef>` |
| `xs:base64Binary` | `std::vector<std::byte>` | `<vector>` `<cstddef>` |

## Qualified Names

| XSD Type | C++ Type | Header |
|----------|----------|--------|
| `xs:QName` | `xb::qname` | `<xb/qname.hpp>` |

A QName stores a namespace URI and a local name. Generated readers resolve
prefixes in the input scope. The default namespace applies to unprefixed
QName values, including values in attributes. Writers may change prefixes
and reserve the binding while the start tag is open. Custom XML writers
that serialize QName values need to implement `qname_value()`.

For global elements, an empty element takes its default or fixed value
from the schema declaration. QName prefixes in that value use the
declaration's namespace bindings, including inside lists and unions.
Explicit text uses the instance bindings. Whitespace counts as text,
and a nilled element keeps its nil state.

As in the runtime validator, length facets have no effect on QName
values. The generator diagnoses QName enumerations and standalone pattern
checks that need a namespace context before writing files.

## Global element bindings

A nillable element uses `xb::nillable<T>`. Index zero holds `xb::nil_value`
with the attributes of a nil element. Index one holds a value of type `T`.
A simple element with no text or child elements receives its default or
fixed value when declared. A nil element stays nil. To check explicit
values against fixed constraints, use a validating reader.

Explicit and implicit `xs:anyType` use `xb::any_element`, including the
outer element. The writer checks the expanded name before emitting it.
Element and attribute names retain their namespace identity. Text and
attribute values remain lexical strings. The subtree does not interpret
`xsi:type` or preserve prefix bindings used only inside strings.

## Missing conversions

The default map has no conversion for `xs:gYear`, `xs:gYearMonth`,
`xs:gMonth`, `xs:gMonthDay`, `xs:gDay`, or `xs:anyAtomicType`. Generation
reports the affected component when it needs one of these conversions.
A custom mapping must supply the necessary parsing and formatting support.
The generator rejects `xs:NOTATION` even with a storage override because
it cannot verify a declared notation and its required enumeration.

## Overriding Defaults

See [Type Mapping](../guides/type-mapping.md) for how to customize these
mappings with a typemap file.

## XSD Construct Mappings

Beyond built-in types, XSD structural constructs also have C++ mappings:

| XSD Construct | C++ Mapping |
|---------------|------------|
| `xs:choice` | `std::variant<alternatives...>` |
| `xs:union` | `std::variant<member_types...>` |
| Optional element (`minOccurs="0"`) | `std::optional<T>` |
| Repeating element (`maxOccurs > 1`) | `std::vector<T>` |
| `xs:list` | `std::vector<T>` |
| `xs:complexType` | `struct` |
| `xs:simpleType` with `xs:enumeration` | `enum class` |
| Substitution group | `std::variant<members...>` |


Choice indices distinguish branches even when they have the same C++
type. Use `std::get<I>` or `std::in_place_index<I>` for such variants.
A repeating choice of a repeating branch holds a vector of variants,
with a vector inside that branch. Consecutive occurrences of the branch
form one collection up to its declared maximum.

## Inline definitions

The schema parser retains an inline definition on its element or attribute.
For example, `element.definition().complex()` gives the anonymous complex
type and `element.type_name()` is empty. An inline list item, restriction
base or union member is available through `simple_type::inline_types()`.
The schema set assigns internal lookup keys when indexing the document.
These keys are private to the set and cannot be used as XML type names.

The C++ generator reserves the names of declared types before assigning
names to inline definitions. For an element named `order`, the default
candidate is `order_type`. A collision produces `order_type_2` or the next
available suffix. Use `--anonymous-type-prefix=local_` to request a
different prefix. This option does not change which XML names resolve.
