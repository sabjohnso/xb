#!/usr/bin/env python3
"""Tests of scripts/feature_coverage.py.  Run: python3 -I scripts/test_feature_coverage.py"""

import contextlib
import io
import json
import pathlib
import random
import shutil
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True  # keep scripts/ free of __pycache__

HERE = pathlib.Path(__file__).resolve().parent
# python3 -I does not put the directory of the script in sys.path.
sys.path.insert(0, str(HERE))
import feature_catalog as catalog  # noqa: E402
import feature_coverage as coverage  # noqa: E402

Feature = catalog.Feature

SCHEMA_FOR_SCHEMAS = """<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
           targetNamespace="http://www.w3.org/2001/XMLSchema">
  <xs:element name="schema">
    <xs:complexType>
      <xs:sequence><xs:element ref="xs:element" minOccurs="0"/></xs:sequence>
      <xs:attribute name="version"/>
    </xs:complexType>
  </xs:element>
  <xs:element name="element"><xs:complexType><xs:attribute name="name"/></xs:complexType></xs:element>
</xs:schema>"""

CATALOG = [
    Feature("xsd:element:schema", "xsd", "XMLSchema.xsd", "element schema"),
    Feature("xsd:element:element", "xsd", "XMLSchema.xsd", "element element"),
    Feature("xsd:attribute:element@name", "xsd", "XMLSchema.xsd", "attribute"),
    Feature("rng:element:interleave", "rng", "Appendix A", "element interleave"),
    Feature("rng:element:element", "rng", "Appendix A", "element element"),
    Feature("rng:attribute:element@name", "rng", "Appendix A", "attribute"),
    Feature("rng:attribute:define@combine", "rng", "Appendix A", "attribute"),
    Feature("rng:value:define@combine=choice", "rng", "Appendix A", "value"),
    Feature("rnc:production:pattern/1", "rnc", "Section 2",
            '"element" nameClass "{" pattern "}"'),
    Feature("rnc:production:pattern/3", "rnc", "Section 2", 'pattern ("," pattern)+'),
    Feature("rnc:production:pattern/9", "rnc", "Section 2", '"list" "{" pattern "}"'),
    Feature("xml:production:elementdecl", "xml", "[45]",
            "elementdecl ::= '<!ELEMENT' S Name S contentspec S? '>'"),
    Feature("xml:production:Mixed", "xml", "[51]", "Mixed ::= '(' S? '#PCDATA' (S?"),
    Feature("xml:production:NotationDecl", "xml", "[82]",
            "NotationDecl ::= '<!NOTATION' S Name S (ExternalID | PublicID) S? '>'"),
    Feature("xml:production:S", "xml", "[3]", "S ::= (#x20 | #x9 | #xD | #xA)+"),
]

RNG_DOCUMENT = """<grammar xmlns="http://relaxng.org/ns/structure/1.0">
  <start><element name="a"><interleave><text/></interleave></element></start>
  <define name="d" combine="choice"><empty/></define>
</grammar>"""


class Documents(unittest.TestCase):
    def setUp(self):
        self.index = coverage.FeatureIndex(CATALOG, SCHEMA_FOR_SCHEMAS)

    def test_schematron_constructs_ignore_foreign_names(self):
        features = catalog.schematron_features()
        index = coverage.FeatureIndex(features, SCHEMA_FOR_SCHEMAS)
        found = index.features_of("sch", '<schema xmlns="http://purl.oclc.org/dml/schematron">'
                                  '<assert/><report xmlns="urn:other"/></schema>')
        self.assertEqual(found, {"schematron:element:schema", "schematron:element:assert"})

    def test_an_xsd_document_uses_the_matcher_of_the_catalog(self):
        found = self.index.features_of(
            "xsd", '<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">'
                   '<xs:element name="e"/></xs:schema>')
        self.assertEqual(found, {"xsd:element:schema", "xsd:element:element",
                                 "xsd:attribute:element@name"})

    def test_a_relax_ng_document_gives_its_elements_attributes_and_values(self):
        found = self.index.features_of("rng", RNG_DOCUMENT)
        self.assertEqual(found, {"rng:element:element", "rng:attribute:element@name",
                                 "rng:element:interleave",
                                 "rng:attribute:define@combine",
                                 "rng:value:define@combine=choice"})

    def test_a_dtd_gives_the_productions_whose_keywords_it_has(self):
        found = self.index.features_of(
            "dtd", "<!ELEMENT a (#PCDATA | b)*>\n<!-- (comment) -->\n")
        self.assertEqual(found, {"xml:production:elementdecl", "xml:production:Mixed"})

    def test_a_production_without_a_keyword_is_never_found(self):
        found = self.index.features_of("dtd", "<!ELEMENT a EMPTY>  \n")
        self.assertNotIn("xml:production:S", found)

    def test_a_compact_schema_gives_its_keywords_and_operators(self):
        found = self.index.features_of(
            "rnc", "element a { text, element b { list { text } } }")
        self.assertEqual(found, {"rnc:production:pattern/1",
                                 "rnc:production:pattern/3",
                                 "rnc:production:pattern/9"})

    def test_a_keyword_counts_only_as_a_whole_word(self):
        found = self.index.features_of("rnc", "element listing { text }")
        self.assertNotIn("rnc:production:pattern/9", found)

    def test_a_document_that_does_not_parse_uses_no_feature(self):
        self.assertEqual(self.index.features_of("xsd", "<xs:schema"), set())
        self.assertEqual(self.index.features_of("rng", "<grammar"), set())

    def test_a_keyword_in_a_dtd_comment_is_not_a_feature(self):
        found = self.index.features_of(
            "dtd", "<!ELEMENT a EMPTY>\n<!-- <!NOTATION n SYSTEM 'x'> -->\n")
        self.assertEqual(found, {"xml:production:elementdecl"})

    def test_a_keyword_in_a_compact_comment_is_not_a_feature(self):
        found = self.index.features_of("rnc", "element a { text } # list { }\n")
        self.assertEqual(found, {"rnc:production:pattern/1"})

    def test_a_relax_ng_value_is_found_without_its_spaces(self):
        found = self.index.features_of(
            "rng", '<grammar xmlns="http://relaxng.org/ns/structure/1.0">'
                   '<define name="d" combine=" choice "><empty/></define></grammar>')
        self.assertEqual(found, {"rng:attribute:define@combine",
                                 "rng:value:define@combine=choice"})

    def test_foreign_relax_ng_elements_and_attributes_are_not_features(self):
        found = self.index.features_of(
            "rng", '<grammar xmlns="http://relaxng.org/ns/structure/1.0"'
                   ' xmlns:x="urn:x"><define name="d" x:combine="choice">'
                   '<x:interleave/><empty/></define></grammar>')
        self.assertEqual(found, set())


class RealDocuments(unittest.TestCase):
    """Runs only when scripts/fetch-specs.py has written specs/."""

    def test_the_features_of_the_docbook_grammar_are_in_the_catalog(self):
        root = HERE.parent
        if not (root / "specs").exists():
            self.skipTest("specs/ is missing: run scripts/fetch-specs.py")
        catalog_ids = {feature.id for feature in catalog.from_tsv(
            (root / "conformance" / "feature-catalog.tsv").read_text(encoding="utf-8"))}
        found = coverage.relax_ng_document_features(
            (root / "test" / "integration" / "docbook" / "schema" / "docbook.rng")
            .read_text(encoding="utf-8"))
        # The index removes the values that are not in the catalog, such as
        # the value of each name attribute.
        structure = {i for i in found if not i.startswith("rng:value:")}
        self.assertIn("rng:element:element", structure)
        self.assertIn("rng:attribute:element@name", structure)
        self.assertTrue(structure <= catalog_ids, sorted(structure - catalog_ids))


def write_log(root, test, files):
    directory = root / test
    directory.mkdir(parents=True)
    for name, text in files.items():
        (directory / name).write_text(text)


def ctest_json(tests):
    return json.dumps({"tests": [
        {"name": name, "properties": [{"name": "LABELS", "value": labels}]}
        for name, labels in tests.items()]})


class Measurement(unittest.TestCase):
    def test_the_log_gives_the_documents_of_the_labeled_tests(self):
        with tempfile.TemporaryDirectory() as tmp:
            log = pathlib.Path(tmp)
            write_log(log, "t_codegen", {"1.dtd": "<!ELEMENT a (#PCDATA)>",
                                         "2.txt": "notes"})
            write_log(log, "t_validate", {"1.dtd": "<!NOTATION n SYSTEM 'x'>"})
            write_log(log, "t_unlabeled", {"1.dtd": "<!ELEMENT b EMPTY>"})
            (log / "stray.dtd").write_text("<!ELEMENT c EMPTY>")
            functions = coverage.test_functions(ctest_json({
                "t_codegen": ["fn:codegen", "other"],
                "t_validate": ["fn:validate", "fn:read"],
                "t_unlabeled": ["other"]}))
            documents = coverage.read_log(log, functions)
        self.assertEqual(documents, [
            ({"codegen"}, "dtd", "<!ELEMENT a (#PCDATA)>"),
            ({"read", "validate"}, "dtd", "<!NOTATION n SYSTEM 'x'>")])

    def test_each_feature_gets_the_functions_of_its_documents(self):
        index = coverage.FeatureIndex(CATALOG, SCHEMA_FOR_SCHEMAS)
        measured = coverage.measure([
            ({"codegen"}, "dtd", "<!ELEMENT a (#PCDATA)>"),
            ({"read", "validate"}, "dtd", "<!NOTATION n SYSTEM 'x'>"),
            ({"read"}, "dtd", "<!ELEMENT b EMPTY>")], index)
        self.assertEqual(measured, {
            "xml:production:elementdecl": {"codegen", "read"},
            "xml:production:Mixed": {"codegen"},
            "xml:production:NotationDecl": {"read", "validate"}})

    def test_the_kind_of_a_document_comes_from_its_extension(self):
        self.assertEqual(coverage.kind_of(pathlib.Path("a/3.rnc")), "rnc")
        self.assertIsNone(coverage.kind_of(pathlib.Path("a/notes.txt")))


class Running(unittest.TestCase):
    def test_each_labeled_test_runs_alone_with_its_own_log_directory(self):
        calls = []

        def fake_ctest(command, environment):
            calls.append((command, environment["XB_FEATURE_LOG"]))
            return 0

        with tempfile.TemporaryDirectory() as tmp:
            log = pathlib.Path(tmp) / "log"
            failed = coverage.run_tests(
                pathlib.Path("/b"), "Release",
                {"a.b": {"read"}, "c": {"codegen"}}, log, jobs=2, runner=fake_ctest)
        self.assertEqual(failed, [])
        self.assertEqual(sorted(calls), [
            (["ctest", "--test-dir", "/b", "-C", "Release", "-R", r"^a\.b$"],
             str(log / "a.b")),
            (["ctest", "--test-dir", "/b", "-C", "Release", "-R", "^c$"],
             str(log / "c"))])

    def test_the_log_of_an_earlier_run_is_removed_before_the_test_runs(self):
        with tempfile.TemporaryDirectory() as tmp:
            log = pathlib.Path(tmp)
            write_log(log, "t", {"old.xsd": "<old/>"})
            seen = []
            coverage.run_tests(
                pathlib.Path("/b"), "Release", {"t": {"read"}}, log, jobs=1,
                runner=lambda command, environment: seen.append(
                    list((log / "t").glob("*"))) or 0)
        self.assertEqual(seen, [[]])

    def test_a_failed_test_is_reported(self):
        with tempfile.TemporaryDirectory() as tmp:
            failed = coverage.run_tests(
                pathlib.Path("/b"), "Release", {"bad": {"read"}, "good": {"read"}},
                pathlib.Path(tmp), jobs=1,
                runner=lambda command, environment: 1 if "^bad$" in command else 0)
        self.assertEqual(failed, ["bad"])


class CoverageFile(unittest.TestCase):
    MEASURED = {"xml:production:Mixed": {"codegen", "read"},
                "xsd:element:schema": {"read"}}

    def test_the_file_lists_the_covered_features_in_catalog_order(self):
        self.assertEqual(coverage.to_tsv(self.MEASURED, CATALOG),
                         "id\tfunctions\n"
                         "xsd:element:schema\tread\n"
                         "xml:production:Mixed\tcodegen,read\n")

    def test_the_file_reads_back_to_the_same_coverage(self):
        text = coverage.to_tsv(self.MEASURED, CATALOG)
        self.assertEqual(coverage.from_tsv(text), self.MEASURED)

    def test_a_lost_function_is_a_loss_and_a_new_one_is_a_gain(self):
        recorded = {"xml:production:Mixed": {"codegen", "read"},
                    "xsd:element:schema": {"read"}}
        measured = {"xml:production:Mixed": {"read"},
                    "xsd:element:element": {"validate"}}
        losses, gains = coverage.compare(recorded, measured)
        self.assertEqual(losses, [("xml:production:Mixed", "codegen"),
                                  ("xsd:element:schema", "read")])
        self.assertEqual(gains, [("xsd:element:element", "validate")])

    def test_the_reader_inverts_the_writer(self):
        rng = random.Random(6)
        for _ in range(200):
            measured = random_coverage(rng)
            self.assertEqual(coverage.from_tsv(coverage.to_tsv(measured, CATALOG)),
                             measured)

    def test_a_function_name_with_a_separator_is_an_error(self):
        for bad in ["a,b", "a\tb", "a\nb", "a\rb", "a\x85b"]:
            with self.subTest(function=bad):
                with self.assertRaises(ValueError):
                    coverage.to_tsv({"xsd:element:schema": {bad}}, CATALOG)

    def test_a_feature_that_is_not_in_the_catalog_is_an_error(self):
        with self.assertRaises(ValueError):
            coverage.to_tsv({"xsd:element:unknown": {"read"}}, CATALOG)

    def test_check_fails_only_for_a_loss(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "cov.tsv"
            path.write_text(coverage.to_tsv({"xsd:element:schema": {"read"}}, CATALOG))
            with contextlib.redirect_stderr(io.StringIO()) as err:
                self.assertEqual(coverage.check(path, {}), 1)
            self.assertEqual(err.getvalue(), "feature_coverage: xsd:element:schema "
                                             "lost its last read test\n")
            with contextlib.redirect_stderr(io.StringIO()):
                gained = {"xsd:element:schema": {"read", "codegen"}}
                self.assertEqual(coverage.check(path, gained), 0)

    def test_without_the_file_each_measured_pair_is_a_gain(self):
        with tempfile.TemporaryDirectory() as tmp:
            with contextlib.redirect_stderr(io.StringIO()) as err:
                status = coverage.check(pathlib.Path(tmp) / "none.tsv",
                                        {"xsd:element:schema": {"read", "codegen"}})
        self.assertEqual(status, 0)
        self.assertEqual(err.getvalue(),
                         "feature_coverage: 2 new (feature, function) pairs; "
                         "run scripts/feature_coverage.py to record them\n")


FUNCTIONS = ["read", "codegen", "validate", "convert"]


def random_coverage(rng):
    """A coverage map over the identifiers of CATALOG: each feature has 1 to
    4 functions."""
    features = rng.sample(CATALOG, rng.randint(0, len(CATALOG)))
    return {feature.id: set(rng.sample(FUNCTIONS, rng.randint(1, len(FUNCTIONS))))
            for feature in features}


def union(a, b):
    return {i: a.get(i, set()) | b.get(i, set()) for i in a.keys() | b.keys()}


class CompareLaws(unittest.TestCase):
    CASES = 200

    def test_a_superset_has_no_loss(self):
        rng = random.Random(7)
        for _ in range(self.CASES):
            recorded = random_coverage(rng)
            superset = union(recorded, random_coverage(rng))
            self.assertEqual(coverage.compare(recorded, superset)[0], [])

    def test_a_coverage_compared_with_itself_has_no_difference(self):
        rng = random.Random(8)
        for _ in range(self.CASES):
            measured = random_coverage(rng)
            self.assertEqual(coverage.compare(measured, measured), ([], []))

    def test_swapped_arguments_swap_the_losses_and_the_gains(self):
        rng = random.Random(9)
        for _ in range(self.CASES):
            a, b = random_coverage(rng), random_coverage(rng)
            losses, gains = coverage.compare(a, b)
            self.assertEqual(coverage.compare(b, a), (gains, losses))


class Main(unittest.TestCase):
    """main with --tests: no test runs; the log is already written."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        tmp = pathlib.Path(self.tmp.name)
        self.catalog = tmp / "catalog.tsv"
        self.catalog.write_text(catalog.to_tsv(CATALOG))
        self.specs = tmp / "specs"
        self.specs.mkdir()
        (self.specs / "XMLSchema.xsd").write_text(SCHEMA_FOR_SCHEMAS)
        self.tests = tmp / "tests.json"
        self.tests.write_text(ctest_json({"t": ["fn:read"]}))
        self.log = tmp / "log"
        write_log(self.log, "t", {"1.dtd": "<!ELEMENT a EMPTY>"})
        self.output = tmp / "coverage.tsv"

    def tearDown(self):
        self.tmp.cleanup()

    def main(self, *options):
        return coverage.main(["feature_coverage", "--log", str(self.log),
                              "--tests", str(self.tests),
                              "--catalog", str(self.catalog),
                              "--specs", str(self.specs), *options,
                              str(self.output)])

    def test_without_check_main_writes_the_file(self):
        self.assertEqual(self.main(), 0)
        self.assertEqual(self.output.read_text(),
                         "id\tfunctions\nxml:production:elementdecl\tread\n")

    def test_check_passes_for_the_written_file_and_fails_for_a_loss(self):
        self.main()
        self.assertEqual(self.main("--check"), 0)
        self.output.write_text(coverage.to_tsv(
            {"xml:production:elementdecl": {"read", "codegen"}}, CATALOG))
        with contextlib.redirect_stderr(io.StringIO()) as err:
            self.assertEqual(self.main("--check"), 1)
        self.assertIn("xml:production:elementdecl lost its last codegen test",
                      err.getvalue())

    def test_without_the_specifications_main_skips_with_status_77(self):
        (self.specs / "XMLSchema.xsd").unlink()
        with contextlib.redirect_stderr(io.StringIO()) as err:
            self.assertEqual(self.main("--check"), 77)
        self.assertIn("specs", err.getvalue())
        self.assertFalse(self.output.exists())

    def test_a_missing_log_directory_is_an_empty_log(self):
        shutil.rmtree(self.log)
        self.assertEqual(self.main(), 0)
        self.assertEqual(self.output.read_text(), "id\tfunctions\n")


if __name__ == "__main__":
    unittest.main()
