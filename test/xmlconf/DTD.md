# DTD conformance cases

The XML runner records the failing phase (parse, translate or compile) and
case IDs even when a subsequent syntax check succeeds. A syntax-only result
establishes well-formedness at most. It contributes to the syntax-only count.
A reader or resource failure cannot establish a DTD validity violation.

## Reductions for issues 59–61

The production numbers refer to XML 1.0 Fifth Edition (`specs/xml10-5e.txt`).
The [parser tests](../unit/dtd_parser_test.cpp) check declarations before
translation. The [translator tests](../unit/dtd_translator_test.cpp) check
the resulting particles, attribute names and type identities.

| Original symptom | Production or phase | Reduced case |
| --- | --- | --- |
| Unexpected character | Name [5], Nmtoken [7], Enumeration [59] | Numeric and dot-prefixed enumeration members |
| Expected name | Name [5] in elementdecl [45] and cp [48] | An element named ID with a child named ANY |
| Expected content spec | contentspec [46], PEReference [69] | A parameter entity supplies an entire group |
| Unexpected percent token | DeclSep [28a], AttDef [53], conditionalSect [61] | Replacements supply markup, attributes or a section keyword |
| Duplicate type | Schema translation | Two elements use the same enumeration attribute name, also an element name |
| Unexpected child or text | Element Valid §3.1, Mixed [51] | ANY accepts declared children and text. Mixed content repeats the choice as a whole |
| Incomplete content | children [47] | An outer star permits zero groups and multiple alternatives |
| Fixed value or XML attribute rejected | AttValue [10], §3.3.3 | Compare normalized character references and use the fixed XML namespace |

The [processor tests](unit/xb_processor_test.cpp) pair invalid instances
and declarations with valid controls. The [runner tests](unit/runner_test.cpp)
exercise external resources, and [document tests](../unit/validation_document_check_test.cpp)
exercise the same library entry point as the CLI.

| Validity rule | Suite examples | Control |
| --- | --- | --- |
| Root Element Type, Unique Element Type, No Duplicate Types | Sun root, el04–05, inv-dtd01, IBM P45 | Matching root and one declaration per type and mixed alternative |
| Element Valid | EdUni E15a–d, E15g–h, Sun empty | Use ANY for markup and literal spaces between children |
| Proper PE nesting | EdUni E14, IBM P49–51, xmltest invalid 002, 005, 006 and not-sa 022 | Put both delimiters in one replacement |
| Standalone declaration | IBM P32, Sun inv-not-sa01–02 and 04–14 | Compare yes and no, then explicitly supply the normalized attribute |
| ID and IDREF | Sun id05, forward and missing references | Use an implied ID and define all referenced IDs by end of input |
| Entity Name, Notation Declared, Notation Attributes | Sun attr01–04, inv-dtd02, IBM P76 | Bind an unparsed entity to a declared notation and use an allowed name |
| Unique tokens, legal defaults, literal list separators | EdUni E2a–b, E9b, E20, E06a–h, Sun attr11–16 | Override legal and illegal defaults with the same valid value |

## Baseline comparison

The six parts with the fixture manifest gave 443 mismatches before the
changes and 324 afterwards. The 119 removed rows comprise 70 false
rejections and 49 false acceptances. No new mismatch was added. The
remaining cases include 313 invalid-token reports, nine missing files,
one XML version mismatch (rmt-e2e-38) and one namespace expectation
(o-p08pass1). Of the invalid-token reports, 301 fail both DTD parsing
and the independent syntax check with this Expat build. See issue 62
for the reader's fifth-edition name coverage.
