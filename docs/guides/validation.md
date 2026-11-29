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

## What the Validator Checks

The validator checks these items:

- The content models of complex types, with their occurrences, and the
  attributes, with their types and their use.
- Simple types: the lexical form, the whitespace rule, all facets of the
  restriction chain, lists and unions.
- `xsi:type`, `xsi:nil`, abstract components, substitution groups, element
  and attribute wildcards, and open content.
- `ID` and `IDREF`.
- Conditional type assignment with tests of the form `@name = 'value'` and
  `@name != 'value'`. A test is false when the attribute is absent.

## Limits

The header `xb/validation/grammar.hpp` lists the limits of the validator.
The main limits are:

- The streaming validator does not evaluate `xs:assert` and `xs:assertion`.
  The generated `validate_<Type>()` functions evaluate the supported subset.
- It does not check `explicitTimezone` and does not apply
  `defaultAttributes`.
- It does not check identity constraints (`xs:key`, `xs:keyref` and
  `xs:unique`), and does not apply `block` and `final`.
- A type alternative with another test is an error of `grammar::compile`
  (and of the code generator).

## Hostile Documents

A document from an untrusted source cannot make the validator use much
time or memory:

- The state of a content model has a limit. A document that exceeds the
  limit gets one error for the element.
- `expat_reader` refuses nesting deeper than 10 000 levels
  (`expat_reader_options::max_depth`).
- RE2 is the default pattern engine. Use `std::regex` only for trusted
  documents, because its run time can grow exponentially with the length of the text.
- The error limit of `check_document` and `xb validate` is 100 by default.

See `SECURITY.md` for more information.
