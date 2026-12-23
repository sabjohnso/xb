# RELAX NG

xb reads RELAX NG schemas in both XML syntax (`.rng`) and Compact Syntax
(`.rnc`), translates them to an internal XSD model, and generates C++ types
using the same code generation pipeline as XSD.

## Supported Formats

| Format | Extension | Parser |
|--------|-----------|--------|
| RELAX NG XML | `.rng` | `rng_xml_parser` |
| RELAX NG Compact | `.rnc` | `rng_compact_parser` |

## Usage

### CLI

```sh
# Generate from RELAX NG XML
xb generate --header-only -o gen/ schema.rng

# Generate from RELAX NG Compact
xb generate --header-only -o gen/ schema.rnc
```

The input format is auto-detected from the file extension.

### CMake

```cmake
xb_add_library(
  TARGET my_types
  SCHEMAS ${CMAKE_CURRENT_SOURCE_DIR}/schema.rng
  MODE HEADER_ONLY)
```

## How Translation Works

The translator follows the start pattern through choices and references.
The first named elements along each path become global declarations. Child
elements remain local even when their definitions have names. A bare root
pattern and a grammar with that start have the same document roots.

Compact syntax predeclares `xsd` for the XML Schema datatype library
(RELAX NG Compact Syntax §4). For example, `element n { xsd:int }` accepts
`<n>42</n>` and rejects `<n>abc</n>`. An explicit declaration of the same
binding is allowed. Conflicting and undeclared datatype prefixes are errors.

The internal XSD model uses the following mappings where representable.

| RELAX NG Pattern | XSD Equivalent |
|------------------|---------------|
| `<element>` | `xs:element` |
| `<attribute>` | `xs:attribute` |
| `<group>` | `xs:sequence` |
| `<interleave>` | `xs:all` |
| `<choice>` | `xs:choice` |
| `<optional>` | `minOccurs="0"` |
| `<zeroOrMore>` | `minOccurs="0" maxOccurs="unbounded"` |
| `<oneOrMore>` | `minOccurs="1" maxOccurs="unbounded"` |
| `<text>` | `xs:string` mixed content |
| `<data type="...">` | XSD built-in type |
| `<define>` / `<ref>` | Named type definitions |

## Example

A RELAX NG Compact schema:

```rnc
default namespace = "http://example.com/addressbook"

start = addressbook

addressbook = element addressbook {
  person+
}

person = element person {
  element name { text },
  element email { text }?
}
```

Generates the same C++ types as the equivalent XSD:

```cpp
struct person {
    std::string name;
    std::optional<std::string> email;
};

struct addressbook {
    std::vector<person> person;
};
```

## Resolving other schemas in C++

Pass the document URI to the parser and supply a resolver to
`rng_simplify`. The resolver receives a URI resolved against the containing
document and any `xml:base` attributes (RELAX NG §§4.5–4.7). It returns
schema text or throws if the resource is unavailable. External schemas
with a `.rnc` suffix use compact syntax. Other resources use XML syntax.
There is no automatic filesystem or network lookup.

```cpp
const std::map<std::string, std::string> files{
    {"mem://schemas/parts/n.rnc", "element n { xsd:int }"}};
auto pattern = xb::rng_compact_parser{}.parse(
    "element list { external 'parts/n.rnc' }", "mem://schemas/list.rnc");
auto grammar = xb::rng_simplify(std::move(pattern),
    [&](const std::string& uri) { return files.at(uri); });
auto schemas = xb::rng_translate(grammar);
```

An `externalRef` inserts a pattern. An `include` merges grammar components
after applying overrides. Only cycles on the active reference path are
errors. Each parsed pattern records its document URI, line and column.
Normalization binds `ref` and `parentRef` in their original scopes before
flattening nested grammars (§4.18). Use `rng_simplify_fragment` for local
rewrites of a standalone pattern without checking document-start rules.

## Converting Between Formats

Use `xb convert` to convert RELAX NG to/from other schema formats:

```sh
# RNG to XSD
xb convert -f xsd schema.rng

# RNC to RNG
xb convert -f rng schema.rnc

# XSD to RNC
xb convert -f rnc schema.xsd
```

See [Schema Conversion](schema-conversion.md) for details.

## Limitations

Wildcard document roots cannot be enumerated as global XSD declarations.
The translator reports them as unsupported. The XSD model also does not
enforce all list, value and datatype-exception constraints.

Some RELAX NG features don't have direct XSD equivalents. The translator
handles these with best-effort approximations:

- **`<interleave>` with repeating children** — XSD `xs:all` has restrictions
  on `maxOccurs` that RELAX NG's `<interleave>` does not
- **`<except>` on name classes** — translated where possible; complex
  exclusions may be simplified
- **Co-occurrence constraints** — RELAX NG can express constraints that XSD
  cannot; these are noted but not enforced in the generated code
