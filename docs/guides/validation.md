# Document Validation

xb can check an XML document against its schema. The validator is
optional. The generated readers do not depend on it, so a program that does
not use it has no added cost.

You can validate a document in two ways:

- Use the `xb validate` command to check from the command line or a script.
- Use the library `xb::validation` to check in a program. The check can run
  in the same pass as a generated reader.

## From the Command Line

```sh
xb validate --schema order.xsd order.xml
xb validate -s a.xsd -s b.xsd doc1.xml doc2.xml
```

Give each schema file with `--schema` (`-s`). The schema can be XSD,
RELAX NG (`.rng` or `.rnc`) or DTD. For an XSD file, `xb validate` also
reads each file that an `xs:include` or an `xs:import` names with a
`schemaLocation`. It resolves the location against the directory of the file
that names it, and it reads each file one time. It ignores a location that is
not a file on disk (for example a URL or a missing file). A schema that needs
such a file then fails with an unresolved reference. `xb validate` does not
follow the locations in a RELAX NG or DTD file.

For each error, `xb validate` writes one line to the standard error:

```text
order.xml:3:4: /{http://example.com/order}order/{http://example.com/order}item[2]: Unexpected element ...
```

The line is `<document>:<line>:<column>: <path>: <message>`. The line
number and the column start at 1, as in the messages of a compiler. An
error for an attribute has the position of its element.

| Option | Description |
|--------|-------------|
| `--schema`, `-s` | A schema file. Repeat the option for more files. |
| `--max-errors=N` | Stop the report for a document after N errors (default 100). |
| `--no-error-limit` | Report all errors. Use it only for trusted documents. |
| `--pattern-engine=ENGINE` | `re2` (the default when xb has RE2) or `std-regex`. |

The exit status is 0 when each document is valid, and 5 when a document is
not valid. See [Exit Codes](../reference/exit-codes.md) for the other
values.

## In a Program

```cpp
#include <xb/expat_reader.hpp>
#include <xb/validation/document_check.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/validating_reader.hpp>
#include <xb/validation/validator.hpp>

namespace val = xb::validation;

// One time: compile the schema set.  A grammar is immutable, and threads
// can share it.
const val::grammar grammar = val::grammar::compile(schemas);

// Check a document text.
const val::document_result result = val::check_document(grammar, xml);

// Or read the document with a generated reader and validate it in the same
// pass.
val::collect_errors errors;
val::validator validator(grammar, errors);
xb::expat_reader inner(xml);
val::validating_reader reader(inner, validator);
reader.read();                         // move to the root element
const auto order = read_order(reader); // the generated read function
reader.read();                         // give the end of the document
```

The parts of `xb::validation`:

| Part | Purpose |
|------|---------|
| `grammar::compile` | Compiles a resolved `schema_set`. It throws `std::invalid_argument` for a schema that it cannot compile. |
| `validator` | Checks the events of one document against a grammar. A validator is for one document. |
| `validating_reader` | An `xml_reader` that gives each event to a validator. It gives the same events as the reader that it wraps. |
| `collect_errors` | Keeps each error. |
| `throw_on_first_error` | Throws `invalid_document` at the first error. |
| `check_document` | Validates a document text. A document that is not well-formed gives the outcome `not_well_formed`. |
| `validate` | Reads a whole document from a reader and reports each error. |

`check_document` collects 100 errors by default. Give `std::nullopt` as the
limit only for a trusted document.

## Generate a grammar

Run `xb generate --generate-grammar -o generated order.xsd` to write
`xb_grammar.hpp` alongside the bindings. Link the program with xb and
include the generated header.

```cpp
#include "xb_grammar.hpp"
#include <xb/validation/document_check.hpp>

auto result = xb::validation::check_document(
    xb_generated::document_grammar(), xml);
```

The header stores the compiled grammar tables. The first call restores
the tables and prepares pattern matchers and predicates. Subsequent calls
share that grammar. No XSD files are needed at run time. Regenerate the
header when changing xb versions or target word size. Use only trusted
generated tables. The table loader assumes all indices and records are valid.

## What the Validator Checks

- Complex content models, occurrences, attributes and their declared types,
  including `defaultAttributes` and `defaultAttributesApply`.
- Simple types, whitespace, restriction facets including `explicitTimezone`,
  lists and unions. QName and NOTATION comparisons resolve prefixes in the
  scope of each value. Patterns still see normalized lexical text.
- `xsi:type`, `xsi:nil`, abstract components, derivation controls and
  substitution groups, including multiple heads in different documents.
- Element and attribute wildcards, namespace and QName exclusions and open
  content.
- `ID`, `IDREF`, and scoped `xs:key`, `xs:unique` and `xs:keyref` tuples.
- Assertions on simple values and subtrees and conditional type assignment.
  Type alternatives see the start tag and are tested in declaration order.

## XSD patterns

Set `grammar_options.simple_types.pattern_engine` or
`simple_type_options.pattern_engine` to `xb::validation_engine::re2` or
`xb::validation_engine::std_regex`. The validator defaults to RE2 when
built with it and to the standard library otherwise. Generated bindings
have their own setting, `codegen_options.pattern_engine`, which defaults
to the standard library so consumers can build without RE2.

xb parses the pattern using XSD 1.1 Part 2, Appendix G, before translating
it for either engine. Section 4.3.4 requires a match of the entire
normalized lexical value. Multiple patterns at one restriction step are
alternatives. Each restriction step must succeed.

| Pattern on valid UTF-8 | Standard library | RE2 |
| --- | --- | --- |
| Literals, grouping, alternatives, repetition, ASCII ranges | Yes | Yes |
| `.` and `[^a]` consume one code point | Yes | Yes |
| Unicode literals and sets such as `[é😀]` | Yes | Yes |
| Non-ASCII ranges such as `[é-ë]` | Unsupported | Yes |
| `\d` and `\w` | Unicode 15.0 | Linked RE2 Unicode version |
| `\i` and `\c` | XML 1.0 fifth edition | XML 1.0 fifth edition |
| Categories such as `\p{L}` and blocks such as `\p{IsBasicLatin}` | Unsupported | RE2 categories and xb’s Unicode 15.0 block table |
| Class subtraction such as `[a-z-[aeiou]]` | Unsupported | Unsupported |

The standard library matches bytes and its built-in classes cannot
provide XSD Unicode semantics. xb translates character sets into UTF-8
byte sequences and groups them before applying quantifiers. RE2 reads
UTF-8 directly. Both accept `٣٤` for `\d+` and `élan` for `\i\c*`.
Unicode versions can differ for newly assigned characters.

- A dot excludes CR and LF. The characters `^` and `$` are literals outside
  classes. Escaping `$` is invalid.
- XSD whitespace `\s` consists of space, tab, CR and LF. The word class
  `\w` includes letters, marks, numbers and symbols, excluding underscores.
  Uppercase class escapes denote complements.
- Neither engine supports the `Cn` category, unknown block names or
  surrogate blocks. RE2 also rejects negated classes that mix `\W` or
  `\p{C}` with other members because these require an intersection.
- xb limits nesting to 256 groups, each numeric repetition bound to 1000
  and translated expressions to 1 MiB. Engine compilation limits may
  be lower, especially for repeated Unicode classes.

During validator compilation, catch `xb::unsupported_schema` first for
unavailable engines, unsupported constructs and engine compilation
limits. It derives from `std::invalid_argument`, which xb throws for
malformed XSD such as a backreference, a lookahead or a second quantifier.
A valid pattern that fails to match produces a validation error.

## Limits

- XPath support includes comparisons, boolean operators, `not()`,
  `exists()`, `empty()`, child counts, unprefixed names and `$value`.
  Examples include `$value gt 0` and `count(item) eq @n`. Generated binding
  readers accept a narrower set of alternative tests than the validator.
- Identity paths support child and attribute steps, wildcards, unions and
  an initial `.//`. Keys and references are matched within the same owner.
- Unimplemented expressions, identity constraint declarations using `ref`,
  and `notQName` tokens `##defined` and `##definedSibling` raise
  `xb::unsupported_schema`. This exception derives from `std::invalid_argument`.
  Catch it first to distinguish unsupported schemas from invalid input.

## Hostile Documents

- The maximum content model state size is
  `state_size_floor + state_size_factor * original_node_count` in
  `grammar_options`. The defaults are 4096 and 16. A zero factor sets a
  fixed limit. Exceeding the limit produces one error for the element.
- Assertions and identity constraints retain the subtree of their owner
  until its end tag. Limit input sizes when validating untrusted documents.
- Each `expat_reader` starts with a fresh budget. Set the inclusive limits
  on `expat_reader_options` before construction. The defaults allow 64 MiB
  of raw input (`max_input_bytes`), 10,000 levels (`max_depth`, root at 1),
  1,000,000 start, end and coalesced text events (`max_events`), and 64 MiB
  of decoded UTF-8 text (`max_text_bytes`). Text also counts toward the
  128 MiB `max_retained_bytes` limit, along with every stored namespace URI,
  local name, attribute value and namespace declaration prefix. Container
  overhead and Expat's internal buffers are outside this count.
  Catch `xb::parse_limit_error` before `xb::schema_input_error` and inspect
  its `limit` member to identify the exhausted resource.
- RE2 is the default when available. Use `std::regex` only for trusted
  documents, because its run time can grow exponentially with the length of the text.
- The error limit of `check_document` and `xb validate` is 100 by default.

See `SECURITY.md` for more information.
