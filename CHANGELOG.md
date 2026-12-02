# Changelog

This file records the changes of each version of xb. It starts with version
0.18.0. The format follows [Keep a Changelog](https://keepachangelog.com/),
and xb uses [semantic versioning](https://semver.org/).

## [0.18.0]

### Incompatible changes

Read these before you upgrade from 0.17.x. The same schema can give other
generated code and other XML.

- **Local elements follow `form` and `elementFormDefault`.** In a schema
  without `elementFormDefault="qualified"`, a local element is in no
  namespace, as XSD requires. Before 0.18.0 the schema parser put each local
  element in the target namespace. The generated code now reads and writes
  such elements without the namespace. To keep the old XML, set
  `elementFormDefault="qualified"` in the schema.
- **`facet_set::pattern` is now `facet_set::patterns`.** The patterns of one
  restriction step are a `std::vector<std::string>`, and a value is valid
  when it matches one of them (XSD 1.1 Part 2, 4.3.4.3). Before 0.18.0 the
  parser kept only one pattern of each step.
- **`whitespace_mode` is in `<xb/whitespace_mode.hpp>`.** `xml_value.hpp`
  includes it, so code that includes `xml_value.hpp` does not change.
- **`ostream_writer` declares the namespace of each name.** It writes
  `xmlns=""` for an element in no namespace inside a default namespace. For a
  name in a namespace without a declaration, it writes a declaration or a
  generated prefix (`ns<n>`).
- **Generated pattern checks use the XSD meaning of the pattern syntax.**
  The dot, `^`, `$`, `\d`, `\w` and the other classes have their XSD meaning
  with both engines. The code generator refuses a pattern with the
  subtraction of a character class (`std::invalid_argument`).
- **A type alternative outside the supported subset stops the code
  generator.** The subset is `@name = 'value'` and `@name != 'value'`.
  Before 0.18.0 the generator skipped such an alternative with a comment.
  The generated condition is now false when the attribute is absent. Before
  0.18.0 the condition `@name != 'value'` was true for an absent attribute.
- **`expat_reader` refuses nesting deeper than 10 000 levels.** Set
  `expat_reader_options::max_depth` for a deeper document from a trusted
  source.
- **A repeated `xs:sequence` or `xs:all` group is a vector of structs.**
  For a group with `maxOccurs` greater than 1 (at the top of a type, nested,
  or through `xs:group ref`), the code generator writes a struct for one
  repetition (`t_group`, `t_group_2`, ...) and a field `group` of type
  `std::vector<t_group>`. The reader and the writer keep the order of the
  repetitions. Before 0.18.0 each element of the group was a vector field of
  the enclosing struct, and the generated code compiled only for some
  schemas. A group that holds a nested sequence or all group, an abstract
  element with a substitution group, or an element with several alternative
  types keeps the old shape (issue 39).
- **The schema parser reads `xs:boolean` values.** An attribute such as
  `nillable="1"` is now true. Before 0.18.0 the parser read it as false.

### Added

- `xb::validation` is an optional validator of XML documents against a
  compiled schema set. See [Document Validation](docs/guides/validation.md).
  A program that does not use it has no added cost.
- `xb validate` validates documents from the command line. The exit status
  is 5 for a document that is not valid. For an XSD file, it reads the files
  that `xs:include` and `xs:import` name with a `schemaLocation` on disk.
- `xb::add_schema_documents` (`<xb/schema_documents.hpp>`) reads XSD
  documents with the documents that they include and import into a
  `schema_set`. It throws `xb::unreadable_schema_file` for a root that is
  not a file, and for a file on disk that it cannot read.
- The schema parser reads all patterns of a restriction step, the
  `whiteSpace` facet, `nillable` and `abstract` on local elements, and
  `anyAttribute` in simple content.
- `expat_reader` has the new options `expat_reader_options::max_depth` and
  `expat_reader_options::parse_chunk_size`. The reader gives expat the
  document in chunks. It finds the Uniform Resource Identifier (URI) of a
  prefix with one hash lookup.
- The RELAX NG compact parser accepts names with letters that are not ASCII.
- The build can run the optional W3C XML Schema Test Suite
  (`-Dxb_BUILD_XSTS=ON`, see `README.md`). With it, `ctest -L xsts-codegen`
  also generates, compiles and runs the code of each valid schema test, and
  checks the round trip of each valid instance.
- `xb::codegen::element_bindings()` (`<xb/codegen.hpp>`) gives, for each
  global element that is not abstract, the C++ type of its value, its
  header, and the code that reads and writes a document with that root
  element. Tests compile, link and run this code for elements of a named,
  an anonymous, a simple, an enumeration, a union and an abstract complex
  type (with `xsi:type`), for types from an imported namespace, for
  `xs:alternative`, and for a nillable element of a complex type. Known
  limits: the binding of a nillable element of a simple type does not read
  `xsi:nil` (issue 76), the bindings ignore the default value (issue 78) and
  the fixed value (issue 79) of an empty element, and the code for a
  restriction of a union with a pattern does not compile (issue 80).
- The build can run two more optional conformance suites: the RELAX NG
  test suite of James Clark (`-Dxb_BUILD_RELAX_NG_SUITE=ON`, label
  `relax-ng-suite`) and the W3C XML Conformance Test Suite for the DTD
  support (`-Dxb_BUILD_XML_CONFORMANCE=ON`, label `xml-conformance`). Each
  compares the results with checked-in expectations files.
- `scripts/fetch-specs.py` downloads the specifications of the supported
  schema languages into `specs/`. `scripts/feature_catalog.py` derives
  `conformance/feature-catalog.tsv`, the list of their features, from the
  normative grammars and the named rules. With `-Dxb_FEATURE_COVERAGE=ON`,
  the test `xb_feature_coverage_gate` fails when a feature loses its last
  test for a function of xb (`conformance/feature-coverage.tsv`).

### Fixed

- A decimal with many trailing zeros parsed in a time that grew with the
  cube of its digits. It now parses in linear time.
- The generated pattern check compiled its regular expression at each call.
  It now compiles it one time.
- The code generator read the value of a type alternative test that holds
  `=` or `!=` incorrectly.
- `schema_set::resolve()` refused the XSD 1.1 built-in types
  `xs:dateTimeStamp`, `xs:dayTimeDuration`, `xs:yearMonthDuration` and
  `xs:anyAtomicType`, so `xb validate` and `xb generate` stopped with
  "unresolved type reference". The schema set and the validator now use one
  table of the built-in simple types. The default type map maps
  `xs:dateTimeStamp` to `xb::date_time`, and the two durations to
  `xb::duration`.
- The error lines of `xb validate` gave the column from 0. They now give it
  from 1, as compilers do. `validation_error::column` stays 0-based.
- The generated reader of an element with an enumeration or a union type
  called `xb::parse<T>`, which the library does not define, so the program
  did not link. The reader now calls the generated parse function, as the
  reader of an attribute does. This also applies to an element in a
  choice, a type alternative and simple content.
- The generated writer of a type alternative with a simple type wrote the
  element two times, one in the other. For an enumeration it did not
  compile. It now writes the value as the text of one element.
- Generated code outside the namespace of a union type called the parse
  function of the union without its namespace, so the call did not
  compile. The call now names the namespace.

### Known limits

- The validator does not evaluate `xs:assert`, does not check identity
  constraints, `explicitTimezone`, `block` or `final`, and does not apply
  `defaultAttributes`. `xb/validation/grammar.hpp` lists all limits.

[0.18.0]: https://github.com/sabjohnso/xb/releases/tag/v0.18.0
