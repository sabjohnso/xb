# RELAX NG schema checks

The XML run tests incorrect schemas directly. The compact run converts the
correct XML schemas to compact syntax and reads them back. The runners supply
each case's resources in memory. A missing resource or unsupported construct
has the verdict `not_checked` and cannot count as a correct rejection (§8).

The table groups the 83 incorrect schemas that previously loaded by the
rule each case exercises in the pinned `spectest.xml`. Numbers are one-based
case numbers. Several cases violate more than one rule. For example, a
forbidden attribute on `start` is a syntax error even if the grammar would
also fail the combine rules.

| RELAX NG section | Cases | Rule |
| --- | --- | --- |
| 3 | 2, 14–16, 43, 74, 76–78, 82 | Grammar components, leaf content, attributes, NCNames and arity |
| 4.16 | 154–161, 166, 183–185 | Name-class exceptions, reserved attributes and built-in datatypes, including unreachable definitions |
| 4.17 | 186–189, 192, 196 | Duplicate or inconsistent combinations |
| 4.18 | 198–199, 201–207 | Missing starts and unresolved local or parent references |
| 4.19 | 211, 214 | Reference expansion loops without an intervening element |
| 7.1.1 | 285–288 | Elements or attributes inside attributes |
| 7.1.2 | 289–294 | Attributes inside repeated groups or interleaves |
| 7.1.3 | 295–303 | Prohibited list content |
| 7.1.4 | 304–311 | Prohibited data exceptions |
| 7.1.5 | 312–327 | Prohibited starts |
| 7.2 | 335 | Adjacent simple values |

The parser checks local syntax. Simplification checks names and bindings
before removing unreachable definitions, then checks contextual restrictions
after reduction. This includes overlapping attributes (§7.3) and interleaved
elements or text (§7.4). The paired tests in `test/unit/rng_parser_test.cpp`
check diagnostic reasons and valid neighbors. The two expectations files
track the remaining translation and instance-validation failures.
