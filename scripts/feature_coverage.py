#!/usr/bin/env python3
"""Measure which features of the catalog the tests use, for each function
of xb, and compare the result with the checked-in coverage file.

With XB_FEATURE_LOG set, the schema readers of xb write each document that
they read into <log>/<test name>/.  The CTest labels "fn:read",
"fn:codegen", "fn:validate" and "fn:convert" give the functions of each
test.  This script maps each document to the identifiers of
conformance/feature-catalog.tsv:
  - an XSD document: with the content models of XMLSchema.xsd, the same
    code that writes the catalog;
  - a Schematron overlay: its supported elements;
  - a RELAX NG document: its elements, attributes and attribute values;
  - a DTD or a RELAX NG compact schema: the productions whose keywords
    (the quoted terminals with a letter, or a declaration such as
    '<!ELEMENT') or, for the compact syntax, operators occur in the text.
    This is an approximation: it does not parse the document.

Usage: scripts/feature_coverage.py --log DIR (--tests JSON | --run BUILD)
                                   [--config C] [--jobs N] [--check]
                                   [--catalog TSV] [--specs DIR] [OUTPUT]
  JSON is the output of `ctest --show-only=json-v1`.  With --run, the
  script gets that list from BUILD, and runs each test with a label fn:*
  alone, with XB_FEATURE_LOG=<log>/<test name>.
  OUTPUT defaults to conformance/feature-coverage.tsv.
  --check fails (exit 1) when a feature lost a function that OUTPUT
  records, and reports the gains without failing.
  Without specs/XMLSchema.xsd, the script exits with 77 (SKIPPED).
Tests: scripts/test_feature_coverage.py
"""

import argparse
import concurrent.futures
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

sys.dont_write_bytecode = True  # keep scripts/ free of __pycache__

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
# python3 -I does not put the directory of the script in sys.path.
sys.path.insert(0, str(HERE))
import feature_catalog as catalog  # noqa: E402

RNG = "{http://relaxng.org/ns/structure/1.0}"
SKIPPED = 77  # the CTest SKIP_RETURN_CODE of the gate: specs/ is missing
SCH = "{http://purl.oclc.org/dml/schematron}"
KINDS = {".sch": "sch", ".xsd": "xsd", ".rng": "rng", ".rnc": "rnc", ".dtd": "dtd"}
LANGUAGE_OF_KIND = {"dtd": "xml", "rnc": "rnc"}
# Brackets and "=" occur in every compact schema; they mark no feature.
COMMON_OPERATORS = {"(", ")", "{", "}", "[", "]", "="}
LITERAL = re.compile(r"'([^']*)'|\"([^\"]*)\"")


def main(argv):
    args = parse_arguments(argv[1:])
    schema_file = args.specs / "XMLSchema.xsd"
    if not schema_file.is_file():
        print(f"feature_coverage: {schema_file} is missing: "
              "run scripts/fetch-specs.py first (the specs/ directory)",
              file=sys.stderr)
        return SKIPPED
    features = read_catalog(args.catalog)
    index = FeatureIndex(features, schema_file.read_text(encoding="utf-8"))
    if args.run:
        listing = subprocess.run(
            ["ctest", "--test-dir", str(args.run), "-C", args.config,
             "--show-only=json-v1"], check=True, capture_output=True, text=True)
        functions = test_functions(listing.stdout)
        failed = run_tests(args.run, args.config, functions, args.log, args.jobs)
        for name in failed:
            print(f"feature_coverage: test {name} failed", file=sys.stderr)
    else:
        functions = test_functions(args.tests.read_text(encoding="utf-8"))
    measured = measure(read_log(args.log, functions), index)
    if args.check:
        return check(args.output, measured)
    else:
        args.output.write_text(to_tsv(measured, features), encoding="utf-8")
        return 0


def parse_arguments(args):
    parser = argparse.ArgumentParser(prog="feature_coverage.py")
    parser.add_argument("--log", type=pathlib.Path, required=True)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--tests", type=pathlib.Path)
    source.add_argument("--run", type=pathlib.Path, metavar="BUILD")
    parser.add_argument("--config", default="Release")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--catalog", type=pathlib.Path,
                        default=ROOT / "conformance" / "feature-catalog.tsv")
    parser.add_argument("--specs", type=pathlib.Path, default=ROOT / "specs")
    parser.add_argument("output", nargs="?", type=pathlib.Path,
                        default=ROOT / "conformance" / "feature-coverage.tsv")
    return parser.parse_args(args)


def read_catalog(path):
    return catalog.from_tsv(path.read_text(encoding="utf-8"))


# --- From documents to features ----------------------------------------------

class FeatureIndex:
    """Maps a document of one kind to the identifiers of the catalog."""

    def __init__(self, features, schema_for_schemas):
        self.ids = {feature.id for feature in features}
        self.schema_for_schemas = catalog.load_schema_for_schemas(schema_for_schemas)
        self.markers = {language: [(feature.id, marker_patterns(feature))
                                   for feature in features
                                   if feature.language == language]
                        for language in LANGUAGE_OF_KIND.values()}

    def features_of(self, kind, text):
        try:
            if kind == "xsd":
                found = catalog.schema_document_features(self.schema_for_schemas, text)
            elif kind == "sch":
                found = {"schematron:element:" + node.tag[len(SCH):]
                         for node in ET.fromstring(text.encode("utf-8")).iter()
                         if node.tag.startswith(SCH)}
            elif kind == "rng":
                found = relax_ng_document_features(text)
            else:
                found = self.marked_features(LANGUAGE_OF_KIND[kind],
                                             without_comments(kind, text))
        except ET.ParseError:
            found = set()
        return found & self.ids

    def marked_features(self, language, text):
        return {feature_id for feature_id, patterns in self.markers[language]
                if any(pattern.search(text) for pattern in patterns)}


def relax_ng_document_features(text):
    root = ET.fromstring(text.encode("utf-8"))
    found = set()
    for node in root.iter():
        if node.tag.startswith(RNG):
            name = node.tag[len(RNG):]
            found.add(f"rng:element:{name}")
            for attribute, value in node.attrib.items():
                if not attribute.startswith("{"):
                    found.add(f"rng:attribute:{name}@{attribute}")
                    found.add(f"rng:value:{name}@{attribute}={value.strip()}")
    return found


def marker_patterns(feature):
    """The patterns of the terminals of a production that show its use: a
    terminal with a letter (a keyword, whole word), a declaration that starts
    with '<!', or an operator of the compact syntax."""
    rhs = feature.description.split("::=", 1)[-1]
    patterns = []
    for single, double in LITERAL.findall(rhs):
        literal = single or double
        if any(c.isalpha() for c in literal) and not literal.startswith("<!"):
            patterns.append(re.compile(r"(?<![\w#])" + re.escape(literal) + r"(?!\w)"))
        elif literal.startswith("<!") or (
                feature.language == "rnc" and literal
                and literal not in COMMON_OPERATORS):
            patterns.append(re.compile(re.escape(literal)))
    return patterns


def without_comments(kind, text):
    if kind == "dtd":
        return re.sub(r"<!--.*?-->", " ", text, flags=re.S)
    else:
        return re.sub(r"#[^\n]*", " ", text)


# --- From the log to the coverage --------------------------------------------

def test_functions(ctest_json):
    """The functions of each test, from its labels fn:<function>."""
    functions = {}
    for test in json.loads(ctest_json).get("tests", []):
        labels = []
        for prop in test.get("properties", []):
            if prop.get("name") == "LABELS":
                labels = prop.get("value", [])
        names = {label[3:] for label in labels if label.startswith("fn:")}
        if names:
            functions[test["name"]] = names
    return functions


def run_tests(build_dir, config, functions, log_dir, jobs, runner=None):
    """Runs each test of functions alone, with its own log directory, and
    gives the names of the tests that failed."""
    runner = runner or run_command

    def run_one(name):
        shutil.rmtree(log_dir / name, ignore_errors=True)
        environment = dict(os.environ, XB_FEATURE_LOG=str(log_dir / name))
        command = ["ctest", "--test-dir", str(build_dir), "-C", config,
                   "-R", f"^{re.escape(name)}$"]
        return name, runner(command, environment)

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        results = list(pool.map(run_one, sorted(functions)))
    return [name for name, status in results if status != 0]


def run_command(command, environment):
    return subprocess.run(command, env=environment, stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL).returncode


def kind_of(path):
    return KINDS.get(path.suffix)


def read_log(log_dir, functions):
    """(functions, kind, text) for each document of a known kind that a
    labeled test wrote into its directory of log_dir."""
    documents = []
    test_dirs = log_dir.iterdir() if log_dir.is_dir() else []
    for test_dir in sorted(p for p in test_dirs if p.is_dir()):
        names = functions.get(test_dir.name)
        if names:
            for document in sorted(test_dir.iterdir()):
                kind = kind_of(document)
                if kind:
                    text = document.read_text(encoding="utf-8", errors="replace")
                    documents.append((names, kind, text))
    return documents


def measure(documents, index):
    """For each feature that a document used, the functions of the tests
    that wrote the document.  documents is the output of read_log."""
    measured = {}
    for names, kind, text in documents:
        for feature_id in index.features_of(kind, text):
            metadata = kind == "sch" and feature_id.split(":")[-1] in catalog.SCH_METADATA
            functions = names & {"read"} if metadata else names
            if functions:
                measured.setdefault(feature_id, set()).update(functions)
    return measured


# --- The coverage file -------------------------------------------------------

def to_tsv(measured, features):
    """One line for each measured feature, in the order of the catalog.  A
    feature that is not in the catalog is an error: the file cannot keep it."""
    unknown = measured.keys() - {feature.id for feature in features}
    if unknown:
        raise ValueError(f"features not in the catalog: {sorted(unknown)}")
    lines = ["id\tfunctions"]
    lines += [f"{feature.id}\t{functions_field(measured[feature.id])}"
              for feature in features if feature.id in measured]
    return "\n".join(lines) + "\n"


def functions_field(functions):
    """The functions as one field: the names in order, with commas between
    them.  A name with a comma, a tab or a line break is an error."""
    for function in functions:
        if "," in function or not catalog.is_one_field(function):
            raise ValueError(f"function {function!r} has a comma, a tab or "
                             f"a line break")
    return ",".join(sorted(functions))


def from_tsv(text):
    recorded = {}
    for line in text.splitlines()[1:]:
        feature_id, functions = line.split("\t")
        recorded[feature_id] = set(functions.split(","))
    return recorded


def compare(recorded, measured):
    """(losses, gains): the (feature, function) pairs that the measurement
    does not have, and the pairs that the file does not have."""
    def pairs(coverage):
        return {(f, fn) for f, fns in coverage.items() for fn in fns}
    old, new = pairs(recorded), pairs(measured)
    return sorted(old - new), sorted(new - old)


def check(path, measured):
    """Exit status 1 when a recorded (feature, function) pair has no test
    now.  Without the file at path, nothing is recorded: each measured pair
    is a gain, and the status is 0."""
    recorded = from_tsv(path.read_text(encoding="utf-8")) if path.exists() else {}
    losses, gains = compare(recorded, measured)
    for feature_id, function in losses:
        print(f"feature_coverage: {feature_id} lost its last {function} test",
              file=sys.stderr)
    if gains:
        print(f"feature_coverage: {len(gains)} new (feature, function) pairs; "
              f"run scripts/feature_coverage.py to record them", file=sys.stderr)
    return 1 if losses else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
