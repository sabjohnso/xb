#!/usr/bin/env python3
"""Derive the features of the supported schema languages from their
normative grammars, and write them as a catalog.

The sources are the pinned files in specs/ (scripts/fetch-specs.py):
  - XMLSchema.xsd, the schema for schema documents of XSD 1.1: each
    element declaration, the attributes of each element, and the
    enumerated values of each attribute;
  - the section headings of XSD 1.1 Part 2: each built-in datatype and
    each constraining facet;
  - appendix A of the RELAX NG specification: each element, attribute and
    attribute value of the RELAX NG schema for RELAX NG;
  - section 2 of the RELAX NG compact syntax: each alternative of each
    production;
  - the numbered productions of XML 1.0 and of Namespaces in XML.
The Schematron subset uses section identifiers and local fixtures.

Usage: scripts/feature_catalog.py [--check] [--specs DIR] [OUTPUT]
  OUTPUT defaults to conformance/feature-catalog.tsv.
  --check compares OUTPUT with the catalog and does not write it.
Exit status: 0 when the catalog is written or current, 1 when it differs
or a source is missing, 77 (SKIPPED) for --check without specs/.
Tests: scripts/test_feature_catalog.py
"""

import argparse
import html
import pathlib
import re
import sys
import typing
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_OUTPUT = ROOT / "conformance" / "feature-catalog.tsv"
SKIPPED = 77

XS = "{http://www.w3.org/2001/XMLSchema}"
RNG = "{http://relaxng.org/ns/structure/1.0}"


class Feature(typing.NamedTuple):
    id: str
    language: str
    section: str
    description: str


SOURCES = ["XMLSchema.xsd", "xsd11-1-structures.txt", "xsd11-2-datatypes.txt",
           "relaxng-20011203.txt", "relaxng-compact-20021121.html",
           "xml10-5e.txt", "xml-names-3e.txt"]


def main(argv):
    args = parse_arguments(argv[1:])
    if all((args.specs / name).exists() for name in SOURCES):
        text = to_tsv(build_catalog(read_sources(args.specs)))
        return check_or_write(args.output, text, args.check)
    else:
        print(f"feature_catalog: {args.specs} has not all specifications; "
              f"run scripts/fetch-specs.py", file=sys.stderr)
        return SKIPPED if args.check else 1


def parse_arguments(args):
    parser = argparse.ArgumentParser(prog="feature_catalog.py")
    parser.add_argument("--check", action="store_true",
                        help="compare OUTPUT with the catalog; do not write it")
    parser.add_argument("--specs", type=pathlib.Path, default=ROOT / "specs",
                        help="the directory that scripts/fetch-specs.py wrote")
    parser.add_argument("output", nargs="?", type=pathlib.Path,
                        default=DEFAULT_OUTPUT)
    return parser.parse_args(args)


def read_sources(specs):
    return {name: (specs / name).read_text(encoding="utf-8") for name in SOURCES}


def check_or_write(output, text, check):
    if check:
        current = is_current(output, text)
        if not current:
            print(f"feature_catalog: {output} is not current; run "
                  f"scripts/feature_catalog.py", file=sys.stderr)
        return 0 if current else 1
    else:
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(text, encoding="utf-8")
        return 0


def is_current(path, text):
    return path.exists() and path.read_text(encoding="utf-8") == text


def build_catalog(texts):
    """The catalog of the sources, given as a map from file name to text."""
    return unique(
        xsd_structure_features(texts["XMLSchema.xsd"])
        + xsd_datatype_features(texts["xsd11-2-datatypes.txt"])
        + relax_ng_features(texts["relaxng-20011203.txt"])
        + relax_ng_compact_features(texts["relaxng-compact-20021121.html"])
        + ebnf_productions(texts["xml10-5e.txt"], "xml")
        + ebnf_productions(texts["xml-names-3e.txt"], "xmlns")
        + xsi_attribute_features(texts["xsd11-1-structures.txt"])
        # The two parts of XSD 1.1 together: one part can have no rule.
        + constraint_rules(texts["xsd11-1-structures.txt"] + "\n"
                           + texts["xsd11-2-datatypes.txt"], "xsd")
        + relax_ng_restrictions(texts["relaxng-20011203.txt"])
        + constraint_rules(texts["xml10-5e.txt"], "xml")
        + constraint_rules(texts["xml-names-3e.txt"], "xmlns")
        + schematron_features())


# ISO/IEC 19757-3:2016, clauses 5.4 and 5.5. The overlay consumes all
# patterns. Phase membership and the title are read as metadata only.
SCH_METADATA = {"active", "phase", "title"}


def schematron_features():
    sections = {"active": "5.4.1", "assert": "5.4.2", "ns": "5.4.7",
                "pattern": "5.4.9", "phase": "5.4.10", "report": "5.4.11",
                "rule": "5.4.12", "schema": "5.4.13", "title": "5.5.15"}
    features = []
    for name, section in sections.items():
        stem = "test/schematron/" + ("report" if name == "report" else "assert")
        role = "metadata" if name in SCH_METADATA else "overlay"
        features.append(Feature(f"schematron:element:{name}", "schematron",
                                f"ISO/IEC 19757-3:2016 {section}",
                                f"{role} {name} {stem}.sch {stem}-pass.xml {stem}-fail.xml"))
    return features


def to_tsv(features):
    lines = ["id\tlanguage\tsection\tdescription"]
    for feature in features:
        if not all(is_one_field(field) for field in feature):
            raise ValueError(f"feature {feature.id!r} has a tab or a line break")
        lines.append("\t".join(feature))
    return "\n".join(lines) + "\n"


def is_one_field(text):
    """True when text has no tab and no line break: it is then one field of a
    line of a TSV file."""
    # splitlines() knows each line break that a reader of the file can see.
    return "\t" not in text and len(f"x{text}x".splitlines()) == 1


def from_tsv(text):
    """The features of a catalog file.  This is the inverse of to_tsv."""
    return [Feature(*line.split("\t")) for line in text.splitlines()[1:]]


def unique(features):
    """The features in order, each one time.  Two different features with
    one identifier are an error: the second one would be lost."""
    kept = {}
    for feature in features:
        if feature.id not in kept:
            kept[feature.id] = feature
        elif kept[feature.id] != feature:
            raise ValueError(f"two features have the identifier {feature.id!r}")
    return list(kept.values())


def nonempty(features, source):
    """A source without features has a format that the script does not know."""
    if features:
        return features
    else:
        raise ValueError(f"no feature found in {source}: its format changed?")


# --- XSD structures: the schema for schema documents -------------------------

def xsd_structure_features(schema_text):
    root = ET.fromstring(schema_text.encode("utf-8"))
    schema = SchemaForSchemas(root)
    features = []
    for decl in schema.element_declarations():
        features += xsd_element_features(schema, decl)
    return nonempty(unique(features), "XMLSchema.xsd")


def xsd_element_features(schema, decl):
    """The element, its attributes and their enumerated values."""
    path = schema.path_of(decl)
    features = [Feature(f"xsd:element:{path}", "xsd", "XMLSchema.xsd",
                        f"element {path}")]
    for name, values in schema.attributes_of(decl):
        features.append(Feature(f"xsd:attribute:{path}@{name}", "xsd",
                                "XMLSchema.xsd", f"attribute {name} of {path}"))
        features += [Feature(f"xsd:value:{path}@{name}={value}", "xsd",
                             "XMLSchema.xsd",
                             f"value {value} of attribute {name} of {path}")
                     for value in values]
    return features


class SchemaForSchemas:
    """The named components of a schema document, and the queries that the
    catalog needs."""

    def __init__(self, root):
        self.root = root
        self.parents = {child: parent for parent in root.iter() for child in parent}
        self.complex_types = self.named("complexType")
        self.simple_types = self.named("simpleType")
        self.attribute_groups = self.named("attributeGroup")
        self.global_elements = self.named("element")
        self.groups = self.named("group")
        self.substitution_members = self.find_substitution_members()

    def path_of(self, decl):
        """The name of a declaration in the identifiers of the catalog: the
        name of a global declaration, else container/name, where the
        container is the nearest global element, named complex type or named
        group."""
        container = self.container_of(decl)
        return decl.get("name") if container is None else \
            f"{container}/{decl.get('name')}"

    def document_features(self, node, decl):
        """The identifiers of the features that an element of a schema
        document uses: the element, its attributes and their values, and the
        same for its children."""
        path = self.path_of(decl)
        found = {f"xsd:element:{path}"}
        attributes = dict(self.attributes_of(decl))
        for name, value in node.attrib.items():
            name = schema_attribute_name(name)
            if name in attributes:
                found.add(f"xsd:attribute:{path}@{name}")
                found |= {f"xsd:value:{path}@{name}={token}"
                          for token in value.split() if token in attributes[name]}
        children = self.children_of(decl)
        for child in node:
            local = child.tag[len(XS):] if child.tag.startswith(XS) else None
            if local in children:
                found |= self.document_features(child, children[local])
        return found

    def children_of(self, decl):
        """The declarations of the child elements that the type of decl
        permits, by local name."""
        found = {}
        type_node = self.type_node_of(decl)
        if type_node is not None:
            self.collect_particles(type_node, found, set())
        return found

    def type_node_of(self, decl):
        """The complex type of decl: its inline xs:complexType, else the
        named complex type of its type attribute, else None."""
        inline = decl.find(XS + "complexType")
        if inline is not None:
            return inline
        else:
            return self.complex_types.get(local_name(decl.get("type", "")))

    def collect_particles(self, node, found, visited):
        for child in node:
            if child.tag == XS + "element" and child.get("name"):
                found[child.get("name")] = child
            elif child.tag == XS + "element" and child.get("ref"):
                for name in self.with_substitutes(local_name(child.get("ref"))):
                    found[name] = self.global_elements[name]
            elif child.tag == XS + "group" and child.get("ref"):
                group = self.groups.get(local_name(child.get("ref")))
                if group is not None and id(group) not in visited:
                    self.collect_particles(group, found, visited | {id(group)})
            elif child.tag == XS + "extension":
                base = self.complex_types.get(local_name(child.get("base", "")))
                if base is not None and id(base) not in visited:
                    self.collect_particles(base, found, visited | {id(base)})
                self.collect_particles(child, found, visited)
            elif child.tag in (XS + "sequence", XS + "choice", XS + "all",
                               XS + "complexContent", XS + "restriction"):
                # A restriction of a complex type states its whole content.
                self.collect_particles(child, found, visited)

    def with_substitutes(self, head, seen=None):
        """head and the global elements in its substitution group, also
        through the substitution group of a member.  seen holds the names
        that the walk found; with it, a cycle of substitution groups ends."""
        seen = set() if seen is None else seen
        seen.add(head)
        names = [head] if head in self.global_elements else []
        for member in self.members_of(head):
            if member not in seen:
                names += self.with_substitutes(member, seen)
        return names

    def members_of(self, head):
        """The global elements that name head in their substitutionGroup."""
        return self.substitution_members.get(head, [])

    def find_substitution_members(self):
        """For each head, the global elements that name it in their
        substitutionGroup."""
        members = {}
        for name, decl in self.global_elements.items():
            for head in decl.get("substitutionGroup", "").split():
                members.setdefault(local_name(head), []).append(name)
        return members

    def named(self, kind):
        return {node.get("name"): node for node in self.root.findall(XS + kind)}

    def element_declarations(self):
        """Each xs:element with a name."""
        for decl in self.root.iter(XS + "element"):
            if decl.get("name") is not None:
                yield decl

    def container_of(self, decl):
        node = self.parents.get(decl)
        while node is not None and node is not self.root:
            parent = self.parents.get(node)
            named = node.get("name") is not None
            if named and parent is self.root:
                return node.get("name")
            node = parent
        return None

    def attributes_of(self, decl):
        """(name, enumerated values) for each attribute of the type of decl."""
        found = {}
        type_node = self.type_node_of(decl)
        if type_node is not None:
            self.collect_attributes(type_node, found, set())
        return sorted(found.items())

    def collect_attributes(self, node, found, visited):
        for child in node:
            if child.tag == XS + "attribute":
                name = child.get("name") or attribute_reference(child.get("ref"))
                if child.get("use") == "prohibited":
                    found.pop(name, None)  # a restriction removes it
                else:
                    found[name] = self.enumerated_values(child)
            elif child.tag == XS + "attributeGroup" and child.get("ref"):
                group = self.attribute_groups.get(local_name(child.get("ref")))
                if group is not None and id(group) not in visited:
                    self.collect_attributes(group, found, visited | {id(group)})
            elif child.tag in (XS + "extension", XS + "restriction"):
                base = self.complex_types.get(local_name(child.get("base", "")))
                if base is not None and id(base) not in visited:
                    self.collect_attributes(base, found, visited | {id(base)})
                self.collect_attributes(child, found, visited)
            elif child.tag in (XS + "complexContent", XS + "simpleContent"):
                self.collect_attributes(child, found, visited)

    def enumerated_values(self, attribute):
        simple = attribute.find(XS + "simpleType")
        if simple is None and attribute.get("type") is not None:
            simple = self.simple_types.get(local_name(attribute.get("type")))
        return sorted(self.values_of(simple, set())) if simple is not None else []

    def values_of(self, simple, visited):
        values = set()
        for node in simple.iter():
            if node.tag == XS + "enumeration":
                values.add(node.get("value"))
            for reference in referenced_types(node):
                named = self.simple_types.get(reference)
                if named is not None and id(named) not in visited:
                    values |= self.values_of(named, visited | {id(named)})
        return values


def xsd_document_features(schema_for_schemas_text, document_text):
    """The identifiers of the catalog features that a schema document uses.
    A document whose root is not an element of the schema for schema
    documents uses no feature."""
    return schema_document_features(load_schema_for_schemas(schema_for_schemas_text),
                                    document_text)


def load_schema_for_schemas(text):
    """The parsed schema for schema documents.  Build it one time for many
    documents: the parse is most of the cost of a call."""
    return SchemaForSchemas(ET.fromstring(text.encode("utf-8")))


def schema_document_features(schema, document_text):
    """xsd_document_features with a schema for schema documents that
    load_schema_for_schemas built."""
    document = ET.fromstring(document_text.encode("utf-8"))
    root = document.tag[len(XS):] if document.tag.startswith(XS) else None
    if root in schema.global_elements:
        return schema.document_features(document, schema.global_elements[root])
    else:
        return set()


XML_NAMESPACE = "{http://www.w3.org/XML/1998/namespace}"


def schema_attribute_name(name):
    """The name of an attribute in the catalog: xml:lang keeps its prefix,
    and an attribute in another namespace has no name (None)."""
    if name.startswith(XML_NAMESPACE):
        return "xml:" + name[len(XML_NAMESPACE):]
    elif name.startswith("{"):
        return None
    else:
        return name


def referenced_types(node):
    if node.tag == XS + "restriction":
        return [local_name(node.get("base", ""))]
    elif node.tag == XS + "union":
        return [local_name(name) for name in node.get("memberTypes", "").split()]
    elif node.tag == XS + "list":
        return [local_name(node.get("itemType", ""))]
    else:
        return []


def local_name(qualified):
    return qualified.split(":")[-1]


def attribute_reference(qualified):
    """xml:lang keeps its prefix; a reference into the XSD namespace does not."""
    return qualified if qualified.startswith("xml:") else local_name(qualified)


# --- XSD datatypes: the section headings of Part 2 ---------------------------

HEADING = re.compile(r"^(3\.[234]|4\.3)\.(\d+) (\w+)\s*$")


def xsd_datatype_features(text):
    features = []
    for line in text.splitlines():
        match = HEADING.match(line)
        if match:
            group, number, name = match.groups()
            kind = "facet" if group == "4.3" else "datatype"
            features.append(Feature(f"xsd:{kind}:{name}", "xsd",
                                    f"Part 2 {group}.{number}", f"{kind} {name}"))
    return nonempty(unique(features), "the headings of XSD Part 2")


# --- RELAX NG: the schema for RELAX NG of appendix A -------------------------

APPENDIX = "A. RELAX NG schema for RELAX NG"


def relax_ng_features(text):
    # The last heading is the appendix itself; a table of contents can
    # repeat the heading before it.
    start = text.index("<grammar", text.rindex(APPENDIX))
    end = text.index("</grammar>", start) + len("</grammar>")
    root = ET.fromstring(text[start:end].encode("utf-8"))
    defines = {node.get("name"): node for node in root.iter(RNG + "define")}
    features = []
    for element in root.iter(RNG + "element"):
        if element.get("name"):
            features += rng_element_features(element, defines)
    return nonempty(unique(features), "the RELAX NG appendix")


def rng_element_features(element, defines):
    name = element.get("name")
    features = [Feature(f"rng:element:{name}", "rng", "Appendix A",
                        f"element {name}")]
    for attribute in rng_attributes(element, defines, set()):
        attr = attribute.get("name")
        features.append(Feature(f"rng:attribute:{name}@{attr}", "rng",
                                "Appendix A", f"attribute {attr} of {name}"))
        features += [Feature(f"rng:value:{name}@{attr}={value}", "rng",
                             "Appendix A",
                             f"value {value!r} of attribute {attr} of {name}")
                     for value in rng_values(attribute)]
    return features


def rng_values(attribute):
    """The value patterns of an attribute; an empty <value/> is the empty
    string."""
    return [(value.text or "").strip() for value in attribute.iter(RNG + "value")]


def rng_attributes(pattern, defines, visited):
    """The named attribute patterns of an element: in its content, and in the
    defines that its content refers to, but not in a nested element."""
    found = []
    for child in pattern:
        if child.tag == RNG + "attribute" and child.get("name"):
            found.append(child)
        elif child.tag == RNG + "ref" and child.get("name") not in visited:
            define = defines.get(child.get("name"))
            if define is not None:
                found += rng_attributes(define, defines,
                                        visited | {child.get("name")})
        elif child.tag != RNG + "element":
            found += rng_attributes(child, defines, visited)
    return found


# --- RELAX NG compact syntax: the productions of section 2 -------------------

PRODUCTION_ROW = re.compile(
    r'<tr valign="baseline"><td>(\w+)</td><td>&nbsp;&nbsp;::=&nbsp;&nbsp;</td>'
    r'<td>(.*?)</td></tr>', re.S)


def relax_ng_compact_features(markup):
    features = []
    for name, body in PRODUCTION_ROW.findall(markup):
        alternatives = re.split(r"<br>\s*\|\s*", body)
        for number, alternative in enumerate(alternatives, start=1):
            features.append(Feature(f"rnc:production:{name}/{number}", "rnc",
                                    "Section 2", plain(alternative)))
    return nonempty(unique(features), "the compact syntax tables")


def plain(markup):
    text = html.unescape(re.sub(r"<[^>]+>", "", markup))
    return " ".join(text.split())


# --- Named rules: constraints, validation rules, restrictions ----------------

# The kinds of named rule of each language, and the short name of each kind
# in the identifiers.  A rule starts a line: "<kind>: <name>".
RULE_KINDS = {
    "xml": [("Validity constraint", "vc"),
            ("Well-formedness constraint", "wfc")],
    "xmlns": [("Namespace constraint", "nsc")],
    "xsd": [("Validation Rule", "validation-rule"),
            ("Schema Component Constraint", "component-constraint"),
            ("Schema Representation Constraint", "representation-constraint"),
            ("Schema Information Set Contribution", "infoset-contribution")],
}


def constraint_rules(text, language):
    """Each named rule of the language in text, one time each."""
    features = []
    for line in text.splitlines():
        for kind, short in RULE_KINDS[language]:
            if line.startswith(kind + ": "):
                name = line[len(kind) + 2:].strip()
                features.append(Feature(f"{language}:{short}:{name}", language,
                                        kind, f"{kind}: {name}"))
    return nonempty(unique(features), f"the {language} rules")


XSI_HEADING = re.compile(r"^2\.7\.(\d) (xsi:.+)$")


def xsi_attribute_features(text):
    """The xsi: attributes of an instance document, from the headings of
    XSD 1.1 Part 1 section 2.7."""
    features = []
    for line in text.splitlines():
        match = XSI_HEADING.match(line)
        if match:
            number, names = match.groups()
            features += [Feature(f"xsd:instance:{name.strip()}", "xsd",
                                 f"Part 1 2.7.{number}", f"attribute {name.strip()}")
                         for name in names.split(",")]
    return nonempty(unique(features), "the headings of XSD Part 1 section 2.7")


RESTRICTION_HEADING = re.compile(r"^(4\.16|7\.\d+(?:\.\d+)?)\. (.+)$")


def relax_ng_restrictions(text):
    """The rules of RELAX NG section 4.16 (constraints of the simplified
    schema) and the leaf sections of section 7 (restrictions)."""
    headings = [match.groups() for match in map(RESTRICTION_HEADING.match,
                                                text.splitlines()) if match]
    numbers = [number for number, _ in headings]
    features = [Feature(f"rng:restriction:{title.strip()}", "rng", number,
                        f"section {number} {title.strip()}")
                for number, title in headings
                if not any(n.startswith(number + ".") for n in numbers)]
    return nonempty(unique(features), "the RELAX NG restrictions")


# --- XML 1.0 and Namespaces in XML: the numbered productions -----------------

PRODUCTION = re.compile(r"^\[(\d+[a-z]?)\]\s+(\w+)\s+::=(.*)$")
# A constraint or a comment follows the right-hand side on the same line.
ANNOTATION = re.compile(r"\[(VC|WFC|NSC):|/\*")


def ebnf_productions(text, language):
    """Each numbered production, with its right-hand side in the
    description.  The right-hand side continues on the indented lines that
    follow, up to a constraint or a comment."""
    lines = text.splitlines()
    features = []
    for index, line in enumerate(lines):
        match = PRODUCTION.match(line)
        if match:
            number, name, rest = match.groups()
            rhs = right_hand_side([rest] + continuation(lines[index + 1:]))
            features.append(Feature(f"{language}:production:{name}", language,
                                    f"[{number}]", f"{name} ::= {rhs}"))
    return nonempty(unique(features), f"the {language} productions")


def continuation(lines):
    """The indented lines at the start of lines."""
    taken = []
    for line in lines:
        if line[:1].isspace() and line.strip():
            taken.append(line)
        else:
            break
    return taken


def right_hand_side(parts):
    text = " ".join(parts)
    return " ".join(ANNOTATION.split(text, maxsplit=1)[0].split())


if __name__ == "__main__":
    sys.exit(main(sys.argv))
