#!/usr/bin/env python3
"""Tests of scripts/feature_catalog.py.  Run: python3 -I scripts/test_feature_catalog.py"""

import contextlib
import io
import pathlib
import random
import string
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True  # keep scripts/ free of __pycache__

HERE = pathlib.Path(__file__).resolve().parent
# python3 -I does not put the directory of the script in sys.path.
sys.path.insert(0, str(HERE))
import feature_catalog as catalog  # noqa: E402

SCHEMA_FOR_SCHEMAS = """<?xml version='1.0'?>
<!DOCTYPE xs:schema [ <!ATTLIST xs:schema id ID #IMPLIED> ]>
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
           targetNamespace="http://www.w3.org/2001/XMLSchema">
  <xs:attributeGroup name="occurs">
    <xs:attribute name="minOccurs" type="xs:nonNegativeInteger"/>
    <xs:attributeGroup ref="xs:occurs"/>
  </xs:attributeGroup>
  <xs:complexType name="openAttrs">
    <xs:attribute name="ext" type="xs:string"/>
    <xs:anyAttribute namespace="##other"/>
  </xs:complexType>
  <xs:complexType name="restricted">
    <xs:complexContent>
      <xs:restriction base="xs:annotated">
        <xs:attribute name="id" use="prohibited"/>
        <xs:attribute name="kind">
          <xs:simpleType>
            <xs:restriction base="xs:token"><xs:enumeration value="x"/></xs:restriction>
          </xs:simpleType>
        </xs:attribute>
      </xs:restriction>
    </xs:complexContent>
  </xs:complexType>
  <xs:simpleType name="modeList"><xs:list itemType="xs:mode"/></xs:simpleType>
  <xs:complexType name="texty">
    <xs:simpleContent>
      <xs:extension base="xs:string">
        <xs:attribute name="modes2" type="xs:modeList"/>
      </xs:extension>
    </xs:simpleContent>
  </xs:complexType>
  <xs:complexType name="annotated">
    <xs:complexContent>
      <xs:extension base="xs:openAttrs">
        <xs:attribute name="id" type="xs:ID"/>
      </xs:extension>
    </xs:complexContent>
  </xs:complexType>
  <xs:simpleType name="mode">
    <xs:restriction base="xs:token">
      <xs:enumeration value="interleave"/>
      <xs:enumeration value="suffix"/>
    </xs:restriction>
  </xs:simpleType>
  <xs:simpleType name="modeSet">
    <xs:union memberTypes="xs:mode">
      <xs:simpleType>
        <xs:restriction base="xs:token"><xs:enumeration value="#all"/></xs:restriction>
      </xs:simpleType>
    </xs:union>
  </xs:simpleType>
  <xs:element name="openContent">
    <xs:complexType>
      <xs:complexContent>
        <xs:extension base="xs:annotated">
          <xs:sequence>
            <xs:element ref="xs:annotation" minOccurs="0"/>
            <xs:element name="any" minOccurs="0">
              <xs:complexType>
                <xs:attribute name="notQName" type="xs:string"/>
              </xs:complexType>
            </xs:element>
          </xs:sequence>
          <xs:attribute name="mode" type="xs:mode"/>
          <xs:attribute name="modes" type="xs:modeSet"/>
          <xs:attributeGroup ref="xs:occurs"/>
          <xs:attribute ref="xml:lang"/>
        </xs:extension>
      </xs:complexContent>
    </xs:complexType>
  </xs:element>
  <xs:element name="annotation" type="xs:openAttrs"/>
  <xs:element name="facet" type="xs:restricted"/>
  <xs:element name="documentation" type="xs:texty"/>
</xs:schema>
"""

DATATYPE_TEXT = """Table of contents
        3.3.1 string
3.2.1 anySimpleType
3.3.1 string
3.4.28 dateTimeStamp
4.3.1 length
4.3.13 Assertions
5.1 Not a datatype
"""

RELAX_NG_TEXT = """A. RELAX NG schema for RELAX NG
before
A. RELAX NG schema for RELAX NG

<grammar ns="http://relaxng.org/ns/structure/1.0"
  xmlns="http://relaxng.org/ns/structure/1.0">
  <start><ref name="pattern"/></start>
  <define name="pattern">
    <choice>
      <element name="interleave">
        <ref name="common-atts"/><ref name="missing"/><ref name="loop"/>
        <element name="inner"><attribute name="x"/></element>
      </element>
      <element><anyName/><empty/></element>
      <element name="define">
        <attribute name="name"><data type="NCName"/></attribute>
        <optional>
          <attribute name="combine">
            <choice><value>choice</value><value>interleave</value></choice>
          </attribute>
        </optional>
      </element>
    </choice>
  </define>
  <define name="common-atts">
    <optional><attribute name="ns"/></optional>
  </define>
  <define name="loop">
    <optional><attribute name="looped"/><ref name="loop"/></optional>
  </define>
</grammar>
B. References
"""

RNC_HTML = (
    '<table><tr valign="baseline"><td>assignMethod</td>'
    '<td>&nbsp;&nbsp;::=&nbsp;&nbsp;</td><td>"<code>=</code>"<br>'
    '| "<code>|=</code>"<br>| "<code>&amp;=</code>"</td></tr>'
    '<tr valign="baseline"><td>start</td><td>&nbsp;&nbsp;::=&nbsp;&nbsp;</td>'
    '<td>"<code>start</code>" <i>assignMethod</i> <i>pattern</i></td></tr>'
    '</table>')

XML_TEXT = """[45]   elementdecl   ::=   '<!ELEMENT' S Name S contentspec S? '>'[VC: x]
[46]   contentspec   ::=   'EMPTY' | 'ANY' | Mixed | children
[4a]   NameChar   ::=   NameStartChar | "-"
[45]   elementdecl   ::=   '<!ELEMENT' S Name S contentspec S? '>'
[76]   NDataDecl   ::=
\t\t\t\tS 'NDATA' S
\t\t\t\tName
\t\t\t[VC: Notation Declared]
Text after the production.
"""


XML_RULES_TEXT = """Validity constraint: ID
Some text.
Well-formedness constraint: PEs in Internal Subset
Validity constraint: ID
"""

STRUCTURES_TEXT = """Table of contents
    2.7.1 xsi:type
2.7.1 xsi:type
2.7.2 xsi:nil
2.7.3 xsi:schemaLocation, xsi:noNamespaceSchemaLocation
Validation Rule: Element Locally Valid (Element)
Schema Component Constraint: Element Declaration Properties Correct
Schema Representation Constraint: Element Declaration Representation OK
Schema Information Set Contribution: Element Validated by Type
"""

RELAX_NG_RULES_TEXT = """4.16. Constraints
In this rule, constraints are checked.
7.1. Contextual restrictions
7.1.1. attribute pattern
7.2. String sequences
8. Conformance
"""

FIXTURE_SOURCES = {
    "XMLSchema.xsd": SCHEMA_FOR_SCHEMAS,
    "xsd11-1-structures.txt": STRUCTURES_TEXT,
    "xsd11-2-datatypes.txt": DATATYPE_TEXT,
    "relaxng-20011203.txt": RELAX_NG_TEXT + RELAX_NG_RULES_TEXT,
    "relaxng-compact-20021121.html": RNC_HTML,
    "xml10-5e.txt": XML_TEXT + XML_RULES_TEXT,
    "xml-names-3e.txt": "[1]   NSAttName   ::=   PrefixedAttName\n"
                        "Namespace constraint: Prefix Declared\n",
}


def ids(features):
    return [f.id for f in features]


class SchemaForSchemas(unittest.TestCase):
    def setUp(self):
        self.features = catalog.xsd_structure_features(SCHEMA_FOR_SCHEMAS)

    def test_global_and_local_elements(self):
        self.assertIn("xsd:element:openContent", ids(self.features))
        self.assertIn("xsd:element:annotation", ids(self.features))
        self.assertIn("xsd:element:openContent/any", ids(self.features))

    def test_a_reference_is_not_a_new_element(self):
        self.assertNotIn("xsd:element:openContent/annotation", ids(self.features))

    def test_attributes_come_from_the_type_its_bases_and_its_groups(self):
        for name in ["id", "mode", "modes", "minOccurs", "xml:lang"]:
            self.assertIn("xsd:attribute:openContent@" + name, ids(self.features))
        self.assertIn("xsd:attribute:openContent/any@notQName", ids(self.features))

    def test_enumerated_values_follow_named_types_and_unions(self):
        found = ids(self.features)
        for value in ["mode=interleave", "mode=suffix", "modes=interleave",
                      "modes=suffix", "modes=#all"]:
            self.assertIn("xsd:value:openContent@" + value, found)

    def test_the_type_attribute_gives_the_attributes(self):
        self.assertIn("xsd:attribute:annotation@ext", ids(self.features))

    def test_a_restriction_keeps_the_base_attributes_except_the_prohibited(self):
        found = ids(self.features)
        self.assertIn("xsd:attribute:facet@ext", found)
        self.assertIn("xsd:value:facet@kind=x", found)
        self.assertNotIn("xsd:attribute:facet@id", found)

    def test_simple_content_and_a_list_of_an_enumeration(self):
        found = ids(self.features)
        self.assertIn("xsd:value:documentation@modes2=interleave", found)
        self.assertIn("xsd:value:documentation@modes2=suffix", found)


MATCHER_SCHEMA = """<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
           targetNamespace="http://www.w3.org/2001/XMLSchema">
  <xs:element name="schema">
    <xs:complexType>
      <xs:sequence>
        <xs:group ref="xs:tops" minOccurs="0" maxOccurs="unbounded"/>
        <xs:element ref="xs:facet" minOccurs="0"/>
      </xs:sequence>
      <xs:attribute name="blockDefault" type="xs:blockSet"/>
    </xs:complexType>
  </xs:element>
  <xs:group name="tops"><xs:choice><xs:element ref="xs:element"/></xs:choice></xs:group>
  <xs:simpleType name="blockSet">
    <xs:list>
      <xs:simpleType>
        <xs:restriction base="xs:token">
          <xs:enumeration value="extension"/><xs:enumeration value="restriction"/>
        </xs:restriction>
      </xs:simpleType>
    </xs:list>
  </xs:simpleType>
  <xs:complexType name="annotated"><xs:attribute name="id"/></xs:complexType>
  <xs:complexType name="topLevelElement">
    <xs:complexContent>
      <xs:extension base="xs:annotated">
        <xs:sequence>
          <xs:element name="alternative" minOccurs="0">
            <xs:complexType><xs:attribute name="test"/></xs:complexType>
          </xs:element>
        </xs:sequence>
        <xs:attribute name="name"/>
      </xs:extension>
    </xs:complexContent>
  </xs:complexType>
  <xs:element name="element" type="xs:topLevelElement"/>
  <xs:element name="facet" abstract="true"/>
  <xs:element name="minInclusive" substitutionGroup="xs:facet">
    <xs:complexType><xs:attribute name="value"/></xs:complexType>
  </xs:element>
</xs:schema>
"""


class DocumentFeatures(unittest.TestCase):
    """The features that one schema document uses, with the identifiers of
    the catalog."""

    def features(self, document):
        return catalog.xsd_document_features(MATCHER_SCHEMA, document)

    def test_elements_attributes_and_list_values_of_a_document(self):
        found = self.features(
            '<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"'
            ' blockDefault="extension restriction">'
            '<xs:element name="e" id="i"><xs:alternative test="x"/></xs:element>'
            '<xs:minInclusive value="1"/></xs:schema>')
        self.assertEqual(found, {
            "xsd:element:schema", "xsd:attribute:schema@blockDefault",
            "xsd:value:schema@blockDefault=extension",
            "xsd:value:schema@blockDefault=restriction",
            "xsd:element:element", "xsd:attribute:element@name",
            "xsd:attribute:element@id",
            "xsd:element:topLevelElement/alternative",
            "xsd:attribute:topLevelElement/alternative@test",
            "xsd:element:minInclusive", "xsd:attribute:minInclusive@value"})

    def test_each_identifier_is_in_the_catalog(self):
        catalog_ids = set(ids(catalog.xsd_structure_features(MATCHER_SCHEMA)))
        found = self.features(
            '<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">'
            '<xs:element name="e"/></xs:schema>')
        self.assertTrue(found <= catalog_ids, found - catalog_ids)

    def test_foreign_elements_and_attributes_are_not_features(self):
        found = self.features(
            '<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"'
            ' xmlns:o="urn:other" o:x="1"><o:extra/></xs:schema>')
        self.assertEqual(found, {"xsd:element:schema"})

    def test_a_document_that_is_not_a_schema_has_no_features(self):
        self.assertEqual(self.features("<doc/>"), set())

    def test_the_real_schema_for_schemas_names_a_local_element(self):
        specs = HERE.parent / "specs"
        if not (specs / "XMLSchema.xsd").exists():
            self.skipTest("specs/ is missing: run scripts/fetch-specs.py")
        sfs = (specs / "XMLSchema.xsd").read_text(encoding="utf-8")
        found = catalog.xsd_document_features(
            sfs,
            '<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">'
            '<xs:complexType name="T"><xs:sequence>'
            '<xs:element name="a" minOccurs="0"/></xs:sequence></xs:complexType>'
            '<xs:simpleType name="S"><xs:restriction base="xs:int">'
            '<xs:minInclusive value="1"/></xs:restriction></xs:simpleType>'
            '</xs:schema>')
        catalog_ids = set(ids(catalog.xsd_structure_features(sfs)))
        self.assertTrue(found <= catalog_ids, found - catalog_ids)
        self.assertIn("xsd:element:minInclusive", found)
        self.assertTrue(any(i.endswith("/element@minOccurs") for i in found), found)

    def test_an_attribute_in_the_xml_namespace_keeps_its_prefix(self):
        found = catalog.xsd_document_features(
            SCHEMA_FOR_SCHEMAS,
            '<xs:openContent xmlns:xs="http://www.w3.org/2001/XMLSchema"'
            ' xml:lang="en"/>')
        self.assertEqual(found, {"xsd:element:openContent",
                                 "xsd:attribute:openContent@xml:lang"})


PARTICLE_SCHEMA = """<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
           targetNamespace="http://www.w3.org/2001/XMLSchema">
  <xs:element name="schema">
    <xs:complexType>
      <xs:sequence>
        <xs:element ref="xs:derived" minOccurs="0"/>
        <xs:element ref="xs:restricted" minOccurs="0"/>
        <xs:element ref="xs:grouped" minOccurs="0"/>
        <xs:element ref="xs:facet" minOccurs="0"/>
      </xs:sequence>
    </xs:complexType>
  </xs:element>
  <xs:complexType name="base">
    <xs:sequence><xs:element name="inherited"/></xs:sequence>
  </xs:complexType>
  <xs:element name="derived">
    <xs:complexType>
      <xs:complexContent>
        <xs:extension base="xs:base">
          <xs:all><xs:element name="own"/></xs:all>
        </xs:extension>
      </xs:complexContent>
    </xs:complexType>
  </xs:element>
  <xs:element name="restricted">
    <xs:complexType>
      <xs:complexContent>
        <xs:restriction base="xs:base">
          <xs:sequence><xs:element name="kept"/></xs:sequence>
        </xs:restriction>
      </xs:complexContent>
    </xs:complexType>
  </xs:element>
  <xs:group name="loop">
    <xs:sequence>
      <xs:element name="looped"/>
      <xs:group ref="xs:loop"/>
      <xs:group ref="xs:missing"/>
    </xs:sequence>
  </xs:group>
  <xs:element name="grouped"><xs:complexType><xs:group ref="xs:loop"/></xs:complexType></xs:element>
  <xs:element name="facet" abstract="true"/>
  <xs:element name="minInclusive" substitutionGroup="xs:facet"/>
  <xs:element name="maxInclusive" substitutionGroup="xs:minInclusive"/>
</xs:schema>
"""

CYCLIC_SUBSTITUTION_SCHEMA = """<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
           targetNamespace="http://www.w3.org/2001/XMLSchema">
  <xs:element name="schema">
    <xs:complexType>
      <xs:sequence><xs:element ref="xs:head" minOccurs="0"/></xs:sequence>
    </xs:complexType>
  </xs:element>
  <xs:element name="head" substitutionGroup="xs:tail"/>
  <xs:element name="tail" substitutionGroup="xs:head"/>
</xs:schema>
"""


def schema_document(content):
    return ('<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">'
            f'{content}</xs:schema>')


class Particles(unittest.TestCase):
    """The child elements that the content model of an element permits."""

    def features(self, content, schema=PARTICLE_SCHEMA):
        return catalog.xsd_document_features(schema, schema_document(content))

    def test_an_extension_adds_its_all_group_to_the_content_of_the_base(self):
        self.assertEqual(
            self.features("<xs:derived><xs:inherited/><xs:own/></xs:derived>"),
            {"xsd:element:schema", "xsd:element:derived",
             "xsd:element:base/inherited", "xsd:element:derived/own"})

    def test_a_restriction_states_its_whole_content(self):
        self.assertEqual(
            self.features("<xs:restricted><xs:inherited/><xs:kept/></xs:restricted>"),
            {"xsd:element:schema", "xsd:element:restricted",
             "xsd:element:restricted/kept"})

    def test_a_group_that_refers_to_itself_or_to_a_missing_group(self):
        self.assertEqual(
            self.features("<xs:grouped><xs:looped/></xs:grouped>"),
            {"xsd:element:schema", "xsd:element:grouped", "xsd:element:loop/looped"})

    def test_a_substitution_group_is_transitive(self):
        self.assertEqual(self.features("<xs:maxInclusive/>"),
                         {"xsd:element:schema", "xsd:element:maxInclusive"})

    def test_a_cycle_of_substitution_groups_ends(self):
        self.assertEqual(self.features("<xs:tail/>", CYCLIC_SUBSTITUTION_SCHEMA),
                         {"xsd:element:schema", "xsd:element:tail"})


class Datatypes(unittest.TestCase):
    def test_datatypes_and_facets_from_the_section_headings(self):
        features = catalog.xsd_datatype_features(DATATYPE_TEXT)
        self.assertEqual(ids(features), [
            "xsd:datatype:anySimpleType", "xsd:datatype:string",
            "xsd:datatype:dateTimeStamp", "xsd:facet:length",
            "xsd:facet:Assertions"])
        self.assertEqual(features[2].section, "Part 2 3.4.28")


class RelaxNg(unittest.TestCase):
    def setUp(self):
        self.features = catalog.relax_ng_features(RELAX_NG_TEXT)

    def test_elements_attributes_and_values_of_the_appendix(self):
        found = ids(self.features)
        for feature in ["rng:element:interleave", "rng:element:define",
                        "rng:attribute:define@name", "rng:attribute:define@combine",
                        "rng:value:define@combine=choice",
                        "rng:value:define@combine=interleave"]:
            self.assertIn(feature, found)

    def test_an_empty_value_is_the_empty_string(self):
        features = catalog.relax_ng_features(
            "A. RELAX NG schema for RELAX NG\n"
            "<grammar xmlns='http://relaxng.org/ns/structure/1.0'>"
            "<start><element name='e'><attribute name='a'><value/></attribute>"
            "</element></start></grammar>")
        self.assertIn("rng:value:e@a=", ids(features))

    def test_a_nested_element_keeps_its_own_attributes(self):
        found = ids(self.features)
        self.assertIn("rng:attribute:inner@x", found)
        self.assertNotIn("rng:attribute:interleave@x", found)

    def test_missing_and_cyclic_references_and_unnamed_elements(self):
        found = ids(self.features)
        self.assertIn("rng:attribute:interleave@looped", found)
        self.assertFalse([i for i in found if "None" in i])

    def test_a_reference_gives_its_attributes_to_the_element(self):
        found = ids(self.features)
        self.assertIn("rng:attribute:interleave@ns", found)
        self.assertNotIn("rng:attribute:common-atts@ns", found)
        self.assertNotIn("rng:attribute:interleave@name", found)


class CompactSyntax(unittest.TestCase):
    def test_each_alternative_of_each_production(self):
        features = catalog.relax_ng_compact_features(RNC_HTML)
        self.assertEqual(ids(features), [
            "rnc:production:assignMethod/1", "rnc:production:assignMethod/2",
            "rnc:production:assignMethod/3", "rnc:production:start/1"])
        self.assertEqual([f.description for f in features],
                         ['"="', '"|="', '"&="', '"start" assignMethod pattern'])


class Rules(unittest.TestCase):
    """The constraints and rules that the texts name: a grammar does not
    show them, but they are requirements too."""

    def test_xml_constraints_once_each(self):
        self.assertEqual(ids(catalog.constraint_rules(XML_RULES_TEXT, "xml")),
                         ["xml:vc:ID", "xml:wfc:PEs in Internal Subset"])

    def test_namespace_constraints(self):
        self.assertEqual(
            ids(catalog.constraint_rules("Namespace constraint: Prefix Declared\n",
                                         "xmlns")),
            ["xmlns:nsc:Prefix Declared"])

    def test_xsd_rules_of_each_kind(self):
        self.assertEqual(ids(catalog.constraint_rules(STRUCTURES_TEXT, "xsd")), [
            "xsd:validation-rule:Element Locally Valid (Element)",
            "xsd:component-constraint:Element Declaration Properties Correct",
            "xsd:representation-constraint:Element Declaration Representation OK",
            "xsd:infoset-contribution:Element Validated by Type"])

    def test_the_xsi_attributes_of_an_instance(self):
        self.assertEqual(ids(catalog.xsi_attribute_features(STRUCTURES_TEXT)), [
            "xsd:instance:xsi:type", "xsd:instance:xsi:nil",
            "xsd:instance:xsi:schemaLocation",
            "xsd:instance:xsi:noNamespaceSchemaLocation"])

    def test_the_relax_ng_restrictions_are_the_leaf_sections(self):
        features = catalog.relax_ng_restrictions(RELAX_NG_RULES_TEXT)
        self.assertEqual(ids(features), ["rng:restriction:Constraints",
                                         "rng:restriction:attribute pattern",
                                         "rng:restriction:String sequences"])
        self.assertEqual([f.section for f in features], ["4.16", "7.1.1", "7.2"])

    def test_a_text_without_rules_is_refused(self):
        for extract in [lambda t: catalog.constraint_rules(t, "xml"),
                        catalog.xsi_attribute_features,
                        catalog.relax_ng_restrictions]:
            with self.assertRaises(ValueError):
                extract("nothing here\n")

    def test_the_catalog_has_the_rules(self):
        found = ids(catalog.build_catalog(FIXTURE_SOURCES))
        for feature in ["xml:vc:ID", "xmlns:nsc:Prefix Declared",
                        "xsd:validation-rule:Element Locally Valid (Element)",
                        "xsd:instance:xsi:nil",
                        "rng:restriction:attribute pattern"]:
            self.assertIn(feature, found)


class Productions(unittest.TestCase):
    def test_each_numbered_production_once(self):
        features = catalog.ebnf_productions(XML_TEXT, "xml")
        self.assertEqual(ids(features), ["xml:production:elementdecl",
                                         "xml:production:contentspec",
                                         "xml:production:NameChar",
                                         "xml:production:NDataDecl"])
        self.assertEqual(features[2].section, "[4a]")

    def test_the_description_keeps_the_right_hand_side(self):
        features = catalog.ebnf_productions(XML_TEXT, "xml")
        self.assertEqual(features[1].description,
                         "contentspec ::= 'EMPTY' | 'ANY' | Mixed | children")
        self.assertEqual(features[0].description,
                         "elementdecl ::= '<!ELEMENT' S Name S contentspec S? '>'")
        self.assertEqual(features[3].description, "NDataDecl ::= S 'NDATA' S Name")

    def test_a_blank_line_ends_the_right_hand_side(self):
        features = catalog.ebnf_productions(
            "[1]   a   ::=   'x'\n\t'y'\n\n\t'z'\n", "xml")
        self.assertEqual(features[0].description, "a ::= 'x' 'y'")

    def test_a_constraint_or_a_comment_ends_the_right_hand_side(self):
        features = catalog.ebnf_productions(
            "[2]   b   ::=   'p' [WFC: q]\n"
            "[3]   c   ::=   'r'\n\t[NSC: s]\n"
            "[4]   d   ::=   't' /* u */\n", "xml")
        self.assertEqual([f.description for f in features],
                         ["b ::= 'p'", "c ::= 'r'", "d ::= 't'"])


class ChangedSources(unittest.TestCase):
    """A source that gives no feature is an error, not an empty part of the
    catalog: the markup of a pinned file can differ from what the script
    expects."""

    def test_each_extractor_refuses_a_source_without_features(self):
        empty_schema = ('<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"/>')
        for extract, source in [
                (catalog.xsd_structure_features, empty_schema),
                (catalog.xsd_datatype_features, "no headings\n"),
                (catalog.relax_ng_compact_features, "<table></table>"),
                (catalog.relax_ng_features,
                 "A. RELAX NG schema for RELAX NG\n"
                 "<grammar xmlns='http://relaxng.org/ns/structure/1.0'/>"),
                (lambda text: catalog.ebnf_productions(text, "xml"), "none\n")]:
            with self.assertRaises(ValueError):
                extract(source)

    def test_the_catalog_is_built_from_texts(self):
        found = ids(catalog.build_catalog(FIXTURE_SOURCES))
        self.assertIn("xsd:element:openContent", found)
        self.assertIn("xmlns:production:NSAttName", found)


class Identity(unittest.TestCase):
    def test_a_repeated_feature_is_kept_once(self):
        feature = catalog.Feature("a:b", "xsd", "1", "one")
        self.assertEqual(catalog.unique([feature, feature]), [feature])

    def test_two_features_with_one_id_are_an_error(self):
        with self.assertRaises(ValueError):
            catalog.unique([catalog.Feature("a:b", "xsd", "1", "one"),
                            catalog.Feature("a:b", "xsd", "2", "two")])


class Arguments(unittest.TestCase):
    def test_an_unknown_option_is_an_error(self):
        with contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit) as stop:
                catalog.main(["feature_catalog", "--chek"])
        self.assertEqual(stop.exception.code, 2)

    def test_specs_needs_a_value(self):
        with contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit) as stop:
                catalog.main(["feature_catalog", "--specs"])
        self.assertEqual(stop.exception.code, 2)


def random_feature(rng):
    """A feature with fields of 1 to 9 characters, without a tab or a line
    break."""
    alphabet = string.ascii_letters + " :@=/#"
    return catalog.Feature(*("".join(rng.choice(alphabet)
                                     for _ in range(rng.randint(1, 9)))
                             for _ in range(4)))


class Output(unittest.TestCase):
    def test_tab_separated_with_a_header(self):
        text = catalog.to_tsv([catalog.Feature("a:b", "xsd", "3.1", "one")])
        self.assertEqual(text, "id\tlanguage\tsection\tdescription\na:b\txsd\t3.1\tone\n")

    def test_each_line_has_four_fields(self):
        rng = random.Random(4)
        for _ in range(200):
            features = [random_feature(rng) for _ in range(rng.randint(0, 5))]
            for line in catalog.to_tsv(features).splitlines():
                self.assertEqual(len(line.split("\t")), 4)

    def test_the_reader_inverts_the_writer(self):
        rng = random.Random(5)
        for _ in range(200):
            features = [random_feature(rng) for _ in range(rng.randint(0, 5))]
            self.assertEqual(catalog.from_tsv(catalog.to_tsv(features)), features)

    def test_a_field_with_a_tab_or_a_line_break_is_an_error(self):
        for bad in ["a\tb", "a\nb", "a\rb", "a\x0bb", "a\x0cb", "a\x1cb",
                    "a\x85b", "a b", "a b"]:
            with self.assertRaises(ValueError):
                catalog.to_tsv([catalog.Feature("a:b", "xsd", "1", bad)])

    def test_a_written_catalog_passes_the_check(self):
        with tempfile.TemporaryDirectory() as tmp:
            specs = pathlib.Path(tmp) / "specs"
            specs.mkdir()
            for name, text in FIXTURE_SOURCES.items():
                (specs / name).write_text(text)
            out = str(pathlib.Path(tmp) / "c.tsv")
            self.assertEqual(catalog.main(["c", "--specs", str(specs), out]), 0)
            self.assertEqual(
                catalog.main(["c", "--check", "--specs", str(specs), out]), 0)

    def test_check_finds_a_difference(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "c.tsv"
            path.write_text("old\n")
            self.assertFalse(catalog.is_current(path, "new\n"))
            path.write_text("new\n")
            self.assertTrue(catalog.is_current(path, "new\n"))

    def test_without_the_specifications_writing_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            with contextlib.redirect_stderr(io.StringIO()):
                status = catalog.main(["c", "--specs", str(pathlib.Path(tmp) / "none"),
                                       str(pathlib.Path(tmp) / "c.tsv")])
            self.assertEqual(status, 1)

    def test_a_changed_catalog_fails_the_check(self):
        with tempfile.TemporaryDirectory() as tmp:
            specs = pathlib.Path(tmp) / "specs"
            specs.mkdir()
            for name, text in FIXTURE_SOURCES.items():
                (specs / name).write_text(text)
            out = pathlib.Path(tmp) / "c.tsv"
            catalog.main(["c", "--specs", str(specs), str(out)])
            out.write_text(out.read_text() + "x\txsd\t1\tadded\n")
            with contextlib.redirect_stderr(io.StringIO()) as err:
                status = catalog.main(["c", "--check", "--specs", str(specs), str(out)])
            self.assertEqual(status, 1)
            self.assertIn("not current", err.getvalue())

    def test_without_the_specifications_the_check_is_skipped(self):
        with tempfile.TemporaryDirectory() as tmp:
            with contextlib.redirect_stderr(io.StringIO()):
                status = catalog.main(["feature_catalog", "--check",
                                       "--specs", str(pathlib.Path(tmp) / "none")])
            self.assertEqual(status, catalog.SKIPPED)


class Schematron(unittest.TestCase):
    def test_sections_and_fixture_links(self):
        features = [f for f in catalog.build_catalog(FIXTURE_SOURCES)
                    if f.language == "schematron"]
        self.assertEqual(len(features), 9)
        for feature in features:
            self.assertRegex(feature.section, r"^ISO/IEC 19757-3:2016 5\.[45]\.\d+$")
            for path in feature.description.split()[-3:]:
                self.assertTrue((HERE.parent / path).is_file(), path)


class RealCatalog(unittest.TestCase):
    """Runs only when scripts/fetch-specs.py has written specs/."""

    def test_known_features_are_in_the_catalog(self):
        specs = HERE.parent / "specs"
        if not (specs / "XMLSchema.xsd").exists():
            self.skipTest("specs/ is missing: run scripts/fetch-specs.py")
        found = ids(catalog.build_catalog(catalog.read_sources(specs)))
        for feature in ["xsd:element:openContent",
                        "xsd:element:topLevelElement/alternative",
                        "xsd:attribute:any@notQName", "xsd:datatype:dateTimeStamp",
                        "xsd:facet:explicitTimezone", "rng:element:interleave",
                        "rng:value:define@combine=interleave",
                        "rnc:production:assignMethod/2",
                        "xml:production:elementdecl", "xml:production:NDataDecl",
                        "xmlns:production:NSAttName"]:
            self.assertIn(feature, found)
        self.assertEqual(len(found), len(set(found)))

    def test_the_features_of_real_schema_documents_are_in_the_catalog(self):
        """The mapper output before the filter of the coverage index."""
        root = HERE.parent
        if not (root / "specs" / "XMLSchema.xsd").exists():
            self.skipTest("specs/ is missing: run scripts/fetch-specs.py")
        catalog_ids = set(ids(catalog.from_tsv(
            (root / "conformance" / "feature-catalog.tsv").read_text(encoding="utf-8"))))
        schema = catalog.load_schema_for_schemas(
            (root / "specs" / "XMLSchema.xsd").read_text(encoding="utf-8"))
        documents = [root / "test" / "feature" / "test_vectors_schema.xsd",
                     *sorted((root / "schema").glob("*.xsd")),
                     *sorted((root / "test" / "integration").rglob("*.xsd"))]
        for document in documents:
            with self.subTest(document=document.relative_to(root)):
                found = catalog.schema_document_features(
                    schema, document.read_text(encoding="utf-8"))
                self.assertTrue(found, "the document uses no feature")
                self.assertTrue(found <= catalog_ids, sorted(found - catalog_ids))


if __name__ == "__main__":
    unittest.main()
