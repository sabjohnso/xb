// Tests for xb::validation::grammar, the compiled form of a schema set.
//
// The grammar compiler accepts each schema that the validator can use, and
// it throws std::invalid_argument for each schema that it cannot compile.
// The tests build schemas from XSD text, so that they use the same model
// as the real programs.

#include "../../src/lib/validation/grammar_model.hpp"

#include <xb/expat_reader.hpp>
#include <xb/schema_error.hpp>
#include <xb/schema_parser.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/validation_error.hpp>
#include <xb/validation/validator.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using xb::validation::grammar;
using xb::validation::grammar_options;

namespace {

  [[maybe_unused]] const bool rapidcheck_defaults_set = [] {
    ::setenv("RC_PARAMS", "max_success=100", /*overwrite=*/0);
    return true;
  }();

  // Wraps `body` in an xs:schema element without a target namespace.
  std::string
  schema_text(const std::string& body) {
    return "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">" + body +
           "</xs:schema>";
  }

  // Parses without resolve(), so that an unresolved reference reaches the
  // grammar compiler.
  xb::schema_set
  parse_set(const std::string& xsd) {
    xb::expat_reader reader(xsd);
    xb::schema_parser parser;
    xb::schema_set set;
    set.add(parser.parse(reader));
    return set;
  }

  bool
  compiles(const std::string& body) {
    const auto set = parse_set(schema_text(body));
    try {
      (void)grammar::compile(set);
      return true;
    } catch (const std::invalid_argument&) { return false; }
  }

  // The number of calls of operator new since the start of the program.  The
  // cost tests use differences of it.  A count does not depend on the speed
  // of the machine, and it is the same in each run.
  std::atomic<std::size_t> allocation_count{0};

  // The number of allocations that `work` makes.  The result of `work` is
  // used, so that the compiler keeps the call.
  template <typename Work>
  std::size_t
  allocations_during(Work work) {
    const std::size_t before = allocation_count.load();
    auto result = work();
    const std::size_t after = allocation_count.load();
    static_cast<void>(sizeof(result));
    return after - before;
  }

} // namespace

// The replacement of the global allocation functions: each call of operator
// new adds one to the count.
void*
operator new(std::size_t size) {
  allocation_count.fetch_add(1, std::memory_order_relaxed);
  if (void* memory = std::malloc(size == 0 ? 1 : size)) {
    return memory;
  } else {
    throw std::bad_alloc();
  }
}

// Keep the malloc/free pair behind the replacement operators. Inlining
// delete alone makes GCC diagnose a mismatched new/free at the call site.
[[gnu::noinline]] void
operator delete(void* memory) noexcept {
  std::free(memory);
}

void
operator delete(void* memory, std::size_t) noexcept {
  ::operator delete(memory);
}

TEST_CASE("grammar: a schema with all kinds of content compiles",
          "[validation][grammar]") {
  CHECK(compiles(R"(
    <xs:element name="root" type="rootType"/>
    <xs:complexType name="rootType">
      <xs:sequence>
        <xs:element name="a" type="xs:string" minOccurs="0"/>
        <xs:choice maxOccurs="unbounded">
          <xs:element name="b" type="xs:int"/>
          <xs:element name="c" type="xs:int"/>
        </xs:choice>
        <xs:any processContents="lax" minOccurs="0"/>
      </xs:sequence>
      <xs:attribute name="id" type="xs:ID"/>
      <xs:anyAttribute/>
    </xs:complexType>)"));
}

TEST_CASE("grammar: an empty schema set compiles", "[validation][grammar]") {
  const xb::schema_set empty;
  CHECK_NOTHROW(grammar::compile(empty));
}

TEST_CASE("grammar: a recursive type compiles", "[validation][grammar]") {
  CHECK(compiles(R"(
    <xs:element name="node" type="nodeType"/>
    <xs:complexType name="nodeType">
      <xs:sequence>
        <xs:element name="node" type="nodeType" minOccurs="0"
                    maxOccurs="unbounded"/>
      </xs:sequence>
    </xs:complexType>)"));
}

TEST_CASE("grammar: a huge maxOccurs compiles", "[validation][grammar]") {
  CHECK(compiles(R"(
    <xs:element name="root">
      <xs:complexType>
        <xs:sequence>
          <xs:element name="a" type="xs:string" maxOccurs="1000000"/>
        </xs:sequence>
      </xs:complexType>
    </xs:element>)"));
}

TEST_CASE("grammar: an unresolved element type throws",
          "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(<xs:element name="root" type="missing"/>)"));
}

TEST_CASE("grammar: an unresolved element reference throws",
          "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:element name="root">
      <xs:complexType>
        <xs:sequence><xs:element ref="missing"/></xs:sequence>
      </xs:complexType>
    </xs:element>)"));
}

TEST_CASE("grammar: an unresolved group reference throws",
          "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:element name="root">
      <xs:complexType>
        <xs:sequence><xs:group ref="missing"/></xs:sequence>
      </xs:complexType>
    </xs:element>)"));
}

TEST_CASE("grammar: an unresolved attribute group reference throws",
          "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:element name="root">
      <xs:complexType><xs:attributeGroup ref="missing"/></xs:complexType>
    </xs:element>)"));
}

TEST_CASE("grammar: an unresolved base type throws", "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:complexType name="t">
      <xs:complexContent>
        <xs:extension base="missing"/>
      </xs:complexContent>
    </xs:complexType>)"));
}

TEST_CASE("grammar: an unresolved attribute type throws",
          "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:complexType name="t">
      <xs:attribute name="a" type="missing"/>
    </xs:complexType>)"));
}

TEST_CASE("grammar: a bad facet value throws", "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:simpleType name="s">
      <xs:restriction base="xs:int">
        <xs:minInclusive value="not-a-number"/>
      </xs:restriction>
    </xs:simpleType>
    <xs:element name="root" type="s"/>)"));
}

TEST_CASE("grammar: a bad pattern throws", "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:simpleType name="s">
      <xs:restriction base="xs:string"><xs:pattern value="(["/></xs:restriction>
    </xs:simpleType>
    <xs:element name="root" type="s"/>)"));
}

TEST_CASE("grammar: a bad facet in a simpleContent restriction throws",
          "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:complexType name="t">
      <xs:simpleContent>
        <xs:restriction base="xs:int">
          <xs:maxInclusive value="x"/>
        </xs:restriction>
      </xs:simpleContent>
    </xs:complexType>
    <xs:element name="root" type="t"/>)"));
}

TEST_CASE("grammar: a group that contains itself throws",
          "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:group name="g">
      <xs:sequence><xs:group ref="g"/></xs:sequence>
    </xs:group>
    <xs:element name="root">
      <xs:complexType><xs:sequence><xs:group ref="g"/></xs:sequence>
      </xs:complexType>
    </xs:element>)"));
}

TEST_CASE("grammar: a group that reaches itself through an element is valid",
          "[validation][grammar]") {
  // The recursion goes through the type of an element.  It is not a cycle
  // of the content model.
  CHECK(compiles(R"(
    <xs:group name="g">
      <xs:choice>
        <xs:element name="leaf" type="xs:string"/>
        <xs:element name="inner" type="u"/>
      </xs:choice>
    </xs:group>
    <xs:complexType name="t">
      <xs:sequence><xs:group ref="g"/></xs:sequence>
    </xs:complexType>
    <xs:complexType name="u">
      <xs:sequence><xs:group ref="g"/></xs:sequence>
    </xs:complexType>
    <xs:element name="root" type="t"/>)"));
}

TEST_CASE(
    "grammar: a group that reaches itself through an element ref is valid",
    "[validation][grammar]") {
  CHECK(compiles(R"(
    <xs:group name="g">
      <xs:choice>
        <xs:element name="leaf" type="xs:string"/>
        <xs:element ref="inner"/>
      </xs:choice>
    </xs:group>
    <xs:complexType name="t">
      <xs:sequence><xs:group ref="g"/></xs:sequence>
    </xs:complexType>
    <xs:complexType name="u">
      <xs:sequence><xs:group ref="g"/></xs:sequence>
    </xs:complexType>
    <xs:element name="inner" type="u"/>
    <xs:element name="root" type="t"/>)"));
}

TEST_CASE("grammar: a type that is its own base throws",
          "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:complexType name="t">
      <xs:complexContent><xs:extension base="t"/></xs:complexContent>
    </xs:complexType>
    <xs:element name="root" type="t"/>)"));
}

TEST_CASE("grammar: an attribute group that contains itself throws",
          "[validation][grammar]") {
  CHECK_FALSE(compiles(R"(
    <xs:attributeGroup name="g"><xs:attributeGroup ref="g"/></xs:attributeGroup>
    <xs:element name="root">
      <xs:complexType><xs:attributeGroup ref="g"/></xs:complexType>
    </xs:element>)"));
}

TEST_CASE("grammar: options select the pattern engine",
          "[validation][grammar]") {
  const auto set = parse_set(schema_text(R"(
    <xs:simpleType name="s">
      <xs:restriction base="xs:string"><xs:pattern value="\p{L}+"/></xs:restriction>
    </xs:simpleType>
    <xs:element name="root" type="s"/>)"));
  grammar_options options;
  options.simple_types.pattern_engine = xb::validation_engine::std_regex;
  CHECK_THROWS_AS(grammar::compile(set, options), xb::unsupported_schema);
  options.simple_types.pattern_engine = xb::validation_engine::re2;
#ifdef XB_HAS_RE2
  CHECK_NOTHROW(grammar::compile(set, options));
  CHECK_NOTHROW(grammar::compile(set));
#else
  CHECK_THROWS_AS(grammar::compile(set, options), xb::unsupported_schema);
  CHECK_THROWS_AS(grammar::compile(set), xb::unsupported_schema);
#endif

}

TEST_CASE("grammar: a copy is usable after the schema set is gone",
          "[validation][grammar]") {
  auto holder = std::make_unique<xb::schema_set>(
      parse_set(schema_text(R"(<xs:element name="root" type="xs:int"/>)")));
  const grammar g = grammar::compile(*holder);
  holder.reset();
  const grammar copy = g;
  CHECK_NOTHROW((void)copy);
}

// The cost of a compilation is a number of allocations, so that the tests do
// not depend on the speed of the machine.  Four times more members must cost
// less than eight times more allocations: a linear cost gives a ratio of
// about four, and a quadratic cost gives a ratio of about sixteen.
namespace {

  constexpr double quadratic_ratio_limit = 8.0;

  std::string
  substitution_group_body(std::size_t members) {
    std::string body =
        "<xs:element name=\"head\"/>"
        "<xs:element name=\"root\"><xs:complexType><xs:sequence>"
        "<xs:element "
        "ref=\"head\"/></xs:sequence></xs:complexType></xs:element>";
    for (std::size_t i = 0; i < members; ++i) {
      body += "<xs:element name=\"m" + std::to_string(i) +
              "\" substitutionGroup=\"head\"/>";
    }
    return body;
  }

  std::string
  choice_body(std::size_t alternatives) {
    std::string body = "<xs:element name=\"root\"><xs:complexType><xs:choice>";
    for (std::size_t i = 0; i < alternatives; ++i) {
      body += "<xs:element name=\"e" + std::to_string(i) + "\"/>";
    }
    return body + "</xs:choice></xs:complexType></xs:element>";
  }

  // The allocations of grammar::compile() for the schema `body`.
  std::size_t
  compile_allocations(const std::string& body) {
    const auto set = parse_set(schema_text(body));
    return allocations_during([&] { return grammar::compile(set); });
  }

} // namespace

TEST_CASE("grammar: a large substitution group costs a linear number of "
          "allocations",
          "[validation][grammar][cost]") {
  const double small =
      double(compile_allocations(substitution_group_body(4000)));
  const double large =
      double(compile_allocations(substitution_group_body(16000)));
  CHECK(large / small < quadratic_ratio_limit);
}

TEST_CASE("grammar: a choice of many alternatives costs a linear number of "
          "allocations",
          "[validation][grammar][cost]") {
  // A left fold of binary choices costs O(k^2) for k alternatives.
  const double small = double(compile_allocations(choice_body(4000)));
  const double large = double(compile_allocations(choice_body(16000)));
  CHECK(large / small < quadratic_ratio_limit);
}

namespace {

  // True when the document `xml` is valid for the grammar of `body`.
  bool
  is_valid(const std::string& body, const std::string& xml) {
    const auto g = grammar::compile(parse_set(schema_text(body)));
    xb::expat_reader reader(xml);
    xb::validation::collect_errors errors;
    xb::validation::validate(reader, g, errors);
    return errors.errors().empty();
  }

  std::string
  counted_body(std::size_t min_occurs, std::size_t max_occurs) {
    return "<xs:element name=\"root\"><xs:complexType><xs:sequence>"
           "<xs:element name=\"a\" type=\"xs:string\" minOccurs=\"" +
           std::to_string(min_occurs) + "\" maxOccurs=\"" +
           std::to_string(max_occurs) +
           "\"/></xs:sequence></xs:complexType></xs:element>";
  }

  std::string
  document_with(std::size_t count) {
    std::string xml = "<root>";
    for (std::size_t i = 0; i < count; ++i) {
      xml += "<a>x</a>";
    }
    return xml + "</root>";
  }

  // A pair (minOccurs, maxOccurs) with 0 <= min <= max <= `limit`, max >= 1.
  // The draws often hit the boundaries: 0, 1, min == max, and the numbers
  // next to the limit.
  rc::Gen<std::pair<std::size_t, std::size_t>>
  gen_occurrence_range(std::size_t limit) {
    const auto max_gen = rc::gen::oneOf(
        rc::gen::just<std::size_t>(1), rc::gen::just(limit),
        rc::gen::just(limit - 1), rc::gen::inRange<std::size_t>(1, 8),
        rc::gen::inRange<std::size_t>(1, limit + 1));
    return rc::gen::mapcat(max_gen, [](std::size_t max_occurs) {
      return rc::gen::map(
          rc::gen::oneOf(
              rc::gen::just<std::size_t>(0), rc::gen::just<std::size_t>(1),
              rc::gen::just(max_occurs), rc::gen::just(max_occurs - 1),
              rc::gen::inRange<std::size_t>(0, max_occurs + 1)),
          [max_occurs](std::size_t min_occurs) {
            return std::make_pair(std::min(min_occurs, max_occurs), max_occurs);
          });
    });
  }

} // namespace

TEST_CASE("law: n children are valid exactly when min <= n <= max",
          "[validation][grammar][law]") {
  CHECK(rc::check("the occurrence range decides", [] {
    const auto max_occurs = *rc::gen::inRange<std::size_t>(1, 7);
    const auto min_occurs = *rc::gen::inRange<std::size_t>(0, max_occurs + 1);
    // The boundaries, and a free draw.
    std::vector<std::size_t> counts{min_occurs, max_occurs, max_occurs + 1};
    if (min_occurs > 0) counts.push_back(min_occurs - 1);
    const auto count = *rc::gen::oneOf(rc::gen::elementOf(counts),
                                       rc::gen::inRange<std::size_t>(0, 10));
    RC_LOG() << min_occurs << ' ' << max_occurs << ' ' << count << '\n';
    RC_ASSERT(
        is_valid(counted_body(min_occurs, max_occurs), document_with(count)) ==
        (min_occurs <= count && count <= max_occurs));
  }));
}

TEST_CASE("law: each occurrence range compiles", "[validation][grammar][law]") {
  // A repeat keeps its range as a counter, so the size of the range does
  // not change what compile() accepts.
  CHECK(rc::check("any maxOccurs value compiles", [] {
    const auto limits = *gen_occurrence_range(2000000);
    const auto min_occurs = limits.first;
    const auto max_occurs = limits.second;
    RC_LOG() << min_occurs << ' ' << max_occurs << '\n';
    RC_CLASSIFY(min_occurs == 0, "optional");
    RC_CLASSIFY(min_occurs == 1, "one required");
    RC_CLASSIFY(min_occurs == max_occurs, "exact count");
    RC_CLASSIFY(max_occurs == 1, "at most one");
    RC_CLASSIFY(max_occurs > 1000000, "near the limit");
    RC_ASSERT(compiles(counted_body(min_occurs, max_occurs)));
  }));
}

TEST_CASE("law: a large range accepts min and max and rejects max + 1 and "
          "min - 1",
          "[validation][grammar][law]") {
  CHECK(rc::check("the boundaries of a large range", [] {
    const auto limits = *gen_occurrence_range(1000);
    const auto min_occurs = limits.first;
    const auto max_occurs = limits.second;
    RC_LOG() << min_occurs << ' ' << max_occurs << '\n';
    RC_CLASSIFY(min_occurs == 0, "optional");
    RC_CLASSIFY(min_occurs == max_occurs, "exact count");
    const auto body = counted_body(min_occurs, max_occurs);
    RC_ASSERT(is_valid(body, document_with(min_occurs)));
    RC_ASSERT(is_valid(body, document_with(max_occurs)));
    RC_ASSERT(!is_valid(body, document_with(max_occurs + 1)));
    if (min_occurs > 0) {
      RC_ASSERT(!is_valid(body, document_with(min_occurs - 1)));
    }
  }));
}

// -- Sequences --------------------------------------------------------------
//
// Laws:
//   - A sequence of n element particles accepts the names e0 .. e(n-1) in
//     this order, and no other list.  (The reference is the list of the
//     numbers 0 .. n-1.)
//   - The work for one child does not depend on the length of the sequence:
//     the derivative through the first leaf makes the same number of
//     allocations for each n (within a small constant).  A sequence that the
//     compiler folds from the left has a derivative that rebuilds the whole
//     left spine, and costs O(n) allocations for each child.
//   - A document of n children costs O(n) allocations, and not O(n^2): four
//     times more children cost less than six times more allocations.

namespace {

  std::string
  child_name(std::size_t number) {
    return "e" + std::to_string(number);
  }

  std::string
  sequence_body(std::size_t count) {
    std::string body =
        "<xs:element name=\"root\"><xs:complexType><xs:sequence>";
    for (std::size_t i = 0; i < count; ++i) {
      body += "<xs:element name=\"" + child_name(i) + "\" type=\"xs:string\"/>";
    }
    return body + "</xs:sequence></xs:complexType></xs:element>";
  }

  std::string
  document_of(const std::vector<std::size_t>& order) {
    std::string xml = "<root>";
    for (const std::size_t number : order) {
      xml += "<" + child_name(number) + ">x</" + child_name(number) + ">";
    }
    return xml + "</root>";
  }

  std::vector<std::size_t>
  in_order(std::size_t count) {
    std::vector<std::size_t> order(count);
    for (std::size_t i = 0; i < count; ++i) {
      order[i] = i;
    }
    return order;
  }

  grammar
  sequence_grammar(std::size_t count) {
    return grammar::compile(parse_set(schema_text(sequence_body(count))));
  }

  // The allocations of the derivative through the first leaf of the content
  // model of the element root, for the child e0.
  std::size_t
  first_child_allocations(const grammar& g) {
    const auto& compiled = xb::validation::detail::grammar_access::compiled(g);
    const auto& element =
        compiled.elements[compiled.global_elements.at(xb::qname("", "root"))];
    const auto& type = compiled.types[element.type];
    const auto first_leaf = type.leaves.front();
    return allocations_during([&] {
      return xb::validation::derive_through(
          type.model, xb::qname("", child_name(0)), first_leaf);
    });
  }

  // The allocations of the validation of a document of `count` children.
  std::size_t
  document_allocations(const grammar& g, std::size_t count) {
    const auto xml = document_of(in_order(count));
    return allocations_during([&] {
      xb::expat_reader reader(xml);
      xb::validation::collect_errors errors;
      xb::validation::validate(reader, g, errors);
      return errors.errors().size();
    });
  }

  // One change of the list 0 .. n-1: none, one number removed, two
  // neighbors swapped, or one number repeated.
  enum class change { none, removed, swapped, repeated };

  std::vector<std::size_t>
  changed(std::vector<std::size_t> order, change kind, std::size_t at) {
    switch (kind) {
      case change::removed:
        order.erase(order.begin() + static_cast<std::ptrdiff_t>(at));
        break;
      case change::swapped:
        std::swap(order[at], order[at + 1]);
        break;
      case change::repeated:
        order.insert(order.begin() + static_cast<std::ptrdiff_t>(at),
                     order[at]);
        break;
      case change::none:
        break;
    }
    return order;
  }

} // namespace

TEST_CASE("law: a sequence accepts its names in order and in no other order",
          "[validation][grammar][sequence][law]") {
  CHECK(rc::check("the list decides", [] {
    const auto count = *rc::gen::inRange<std::size_t>(2, 12);
    const auto kind = *rc::gen::element(change::none, change::removed,
                                        change::swapped, change::repeated);
    const auto at = *rc::gen::inRange<std::size_t>(0, count - 1);
    const auto order = changed(in_order(count), kind, at);
    RC_CLASSIFY(kind == change::none, "unchanged");
    RC_CLASSIFY(kind == change::removed, "one removed");
    RC_CLASSIFY(kind == change::swapped, "two swapped");
    RC_CLASSIFY(kind == change::repeated, "one repeated");
    const auto errors = [&] {
      xb::expat_reader reader(document_of(order));
      xb::validation::collect_errors collected;
      xb::validation::validate(reader, sequence_grammar(count), collected);
      return collected.errors();
    }();
    RC_ASSERT(errors.empty() == (order == in_order(count)));
  }));
}

TEST_CASE("law: the work for one child does not depend on the length of the "
          "sequence",
          "[validation][grammar][sequence][cost][law]") {
  constexpr std::size_t slack = 8;
  const std::size_t base = first_child_allocations(sequence_grammar(2));
  CHECK(rc::check("allocations of the first child", [base] {
    const auto count = *rc::gen::inRange<std::size_t>(2, 300);
    RC_CLASSIFY(count < 20, "short sequence");
    RC_CLASSIFY(count >= 150, "long sequence");
    RC_ASSERT(first_child_allocations(sequence_grammar(count)) <= base + slack);
  }));
}

TEST_CASE("grammar: the allocations of a document grow with the number of "
          "children, and not with its square",
          "[validation][grammar][sequence][cost]") {
  const auto small_grammar = sequence_grammar(100);
  const auto large_grammar = sequence_grammar(400);
  const double small = double(document_allocations(small_grammar, 100));
  const double large = double(document_allocations(large_grammar, 400));
  CHECK(large / small < 6.0);
}

TEST_CASE("grammar: state limits preserve defaults and saturate safely",
          "[validation][grammar]") {
  grammar_options opts;
  CHECK(opts.state_size_floor == 4096);
  CHECK(opts.state_size_factor == 16);
  const auto max = std::numeric_limits<std::size_t>::max();
  CHECK(xb::validation::detail::state_size_limit(max, opts) == max);
  opts.state_size_factor = 0;
  CHECK(xb::validation::detail::state_size_limit(max, opts) == 4096);
  opts.state_size_factor = 3;
  opts.state_size_floor = max - 4;
  CHECK(xb::validation::detail::state_size_limit(1, opts) == max - 1);
  CHECK(xb::validation::detail::state_size_limit(2, opts) == max);
}
