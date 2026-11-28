// Tests for the error types and the validating_reader decorator of
// xb::validation.
//
// The property tests state the laws that are in the file comments of
// validation_error.hpp and validating_reader.hpp.  The reference for each
// law is a plain expat_reader over the same document.  The documents are
// random trees of elements with attributes and text.  Their text holds
// line breaks and escaped characters, so that line and column numbers
// differ from event to event.

#include <xb/expat_reader.hpp>
#include <xb/validation/document_handler.hpp>
#include <xb/validation/validating_reader.hpp>
#include <xb/validation/validation_error.hpp>
#include <xb/xml_io.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using xb::qname;
using xb::xml_node_type;
using xb::validation::collect_errors;
using xb::validation::document_handler;
using xb::validation::invalid_document;
using xb::validation::throw_on_first_error;
using xb::validation::validating_reader;
using xb::validation::validation_error;

namespace {

  // Each property runs 300 cases unless RC_PARAMS in the environment says
  // otherwise.
  [[maybe_unused]] const bool rapidcheck_defaults_set = [] {
    ::setenv("RC_PARAMS", "max_success=300", /*overwrite=*/0);
    return true;
  }();

  // -- Documents ----------------------------------------------------------

  // An element.  texts[i] comes before children[i]; the last text comes
  // after the last child.  So texts.size() == children.size() + 1.
  struct tree {
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<std::string> texts;
    std::vector<tree> children;
  };

  std::string
  escape(const std::string& raw) {
    std::string out;
    for (char c : raw) {
      if (c == '&')
        out += "&amp;";
      else if (c == '<')
        out += "&lt;";
      else if (c == '"')
        out += "&quot;";
      else
        out += c;
    }
    return out;
  }

  void
  serialize_into(const tree& t, std::string& out) {
    out += '<' + t.name;
    for (const auto& [key, value] : t.attributes)
      out += ' ' + key + "=\"" + escape(value) + '"';
    out += '>';
    for (std::size_t i = 0; i < t.children.size(); ++i) {
      out += escape(t.texts[i]);
      serialize_into(t.children[i], out);
    }
    out += escape(t.texts.back());
    out += "</" + t.name + '>';
  }

  std::string
  serialize(const tree& root) {
    std::string body;
    serialize_into(root, body);
    // The root declares the prefix that some names use.
    const auto first_end = body.find('>');
    return "<?xml version=\"1.0\"?>\n" + body.substr(0, first_end) +
           " xmlns:p=\"urn:p\"" + body.substr(first_end);
  }

  rc::Gen<std::string>
  gen_text() {
    // Empty text, plain text, line breaks and characters that need escapes.
    return rc::gen::mapcat(rc::gen::inRange<std::size_t>(0, 8), [](auto n) {
      return rc::gen::map(
          rc::gen::container<std::vector<char>>(
              n, rc::gen::elementOf(std::string("ab \n\t&<\""))),
          [](const std::vector<char>& chars) {
            return std::string(chars.begin(), chars.end());
          });
    });
  }

  using attribute_list = std::vector<std::pair<std::string, std::string>>;

  rc::Gen<attribute_list>
  gen_attributes() {
    // Each attribute name is present or absent, so the names are unique.
    auto one = [](const char* key) {
      return rc::gen::map(
          rc::gen::oneOf(rc::gen::just(std::optional<std::string>{}),
                         rc::gen::map(gen_text(),
                                      [](std::string s) {
                                        return std::optional<std::string>{
                                            std::move(s)};
                                      })),
          [key](std::optional<std::string> v) {
            return std::pair<std::string, std::optional<std::string>>{
                key, std::move(v)};
          });
    };
    return rc::gen::map(rc::gen::tuple(one("id"), one("k"), one("p:q")),
                        [](auto triple) {
                          attribute_list out;
                          auto add = [&out](const auto& entry) {
                            if (entry.second)
                              out.emplace_back(entry.first, *entry.second);
                          };
                          add(std::get<0>(triple));
                          add(std::get<1>(triple));
                          add(std::get<2>(triple));
                          return out;
                        });
  }

  rc::Gen<tree>
  gen_tree(int depth) {
    auto gen_children = [depth]() -> rc::Gen<std::vector<tree>> {
      if (depth == 0) return rc::gen::just(std::vector<tree>{});
      return rc::gen::mapcat(
          rc::gen::inRange<std::size_t>(0, 4), [depth](std::size_t n) {
            return rc::gen::container<std::vector<tree>>(
                n, rc::gen::lazy([depth] { return gen_tree(depth - 1); }));
          });
    };
    return rc::gen::mapcat(gen_children(), [](std::vector<tree> kids) {
      const auto count = kids.size();
      return rc::gen::apply(
          [kids](std::string name, attribute_list attributes,
                 std::vector<std::string> texts) {
            return tree{std::move(name), std::move(attributes),
                        std::move(texts), kids};
          },
          rc::gen::elementOf(std::vector<std::string>{"a", "b", "item", "p:x"}),
          gen_attributes(),
          rc::gen::container<std::vector<std::string>>(count + 1, gen_text()));
    });
  }

  rc::Gen<std::string>
  gen_document() {
    return rc::gen::map(gen_tree(3),
                        [](const tree& t) { return serialize(t); });
  }

  void
  classify_document(const std::string& doc) {
    RC_CLASSIFY(doc.find("<a") != std::string::npos ||
                    doc.find("<b") != std::string::npos ||
                    doc.find("<item") != std::string::npos,
                "has child element");
    RC_CLASSIFY(doc.find(" id=") != std::string::npos, "has attribute");
    RC_CLASSIFY(doc.find("&amp;") != std::string::npos, "has escape");
    RC_CLASSIFY(doc.find('\n', 22) != std::string::npos, "has line break");
    RC_CLASSIFY(doc.find("<p:x") != std::string::npos, "has prefixed name");
  }

  // -- Events -------------------------------------------------------------

  struct event {
    xml_node_type type = xml_node_type::characters;
    qname name;
    std::vector<std::pair<qname, std::string>> attributes;
    std::string text;
    std::size_t depth = 0;
    std::size_t line = 0;
    std::size_t column = 0;
    bool
    operator==(const event&) const = default;
  };

  event
  snapshot(const xb::xml_reader& r) {
    event e;
    e.type = r.node_type();
    e.depth = r.depth();
    e.line = r.line();
    e.column = r.column();
    if (e.type == xml_node_type::characters) {
      e.text = std::string(r.text());
    } else {
      e.name = r.name();
    }
    if (e.type == xml_node_type::start_element) {
      for (std::size_t i = 0; i < r.attribute_count(); ++i) {
        const auto value = std::string(r.attribute_value(i));
        e.attributes.emplace_back(r.attribute_name(i), value);
        // The by-index and the by-name accessors must agree.
        if (std::string(r.attribute_value(r.attribute_name(i))) != value)
          e.attributes.emplace_back(qname{"", "!mismatch"}, value);
      }
    }
    return e;
  }

  std::vector<event>
  drain(xb::xml_reader& r) {
    std::vector<event> out;
    while (r.read())
      out.push_back(snapshot(r));
    return out;
  }

  // Goes to the n-th start_element (counted from 0).  Stops at the last
  // one when the document has fewer.  Returns false when it has none.
  bool
  advance_to_start(xb::xml_reader& r, std::size_t n) {
    std::size_t seen = 0;
    bool found = false;
    while (r.read()) {
      if (r.node_type() == xml_node_type::start_element) {
        found = true;
        if (seen == n) break;
        ++seen;
      }
    }
    return found;
  }

  // A handler that records what it sees.
  class recording_handler final : public document_handler {
  public:
    void
    on_event(const xb::xml_reader& reader) override {
      events.push_back(snapshot(reader));
    }

    void
    on_end_of_document() override {
      ++end_calls;
    }

    std::vector<event> events;
    int end_calls = 0;
  };

  // A handler that throws at the event with index throw_at, or at the end.
  class throwing_handler final : public document_handler {
  public:
    explicit throwing_handler(std::size_t throw_at, bool throw_at_end = false)
        : throw_at_(throw_at), throw_at_end_(throw_at_end) {}

    void
    on_event(const xb::xml_reader&) override {
      if (count_++ == throw_at_) throw std::logic_error("event");
    }

    void
    on_end_of_document() override {
      ++end_calls;
      if (throw_at_end_) throw std::logic_error("end");
    }

    std::size_t end_calls = 0;

  private:
    std::size_t throw_at_;
    bool throw_at_end_;
    std::size_t count_ = 0;
  };

  // An inner reader whose read() throws, as a reader does for bad XML.
  class failing_reader final : public xb::xml_reader {
  public:
    bool
    read() override {
      throw std::runtime_error("parse error");
    }

    xml_node_type
    node_type() const override {
      return xml_node_type::characters;
    }

    const qname&
    name() const override {
      return name_;
    }

    std::size_t
    attribute_count() const override {
      return 0;
    }

    const qname&
    attribute_name(std::size_t) const override {
      return name_;
    }

    std::string_view
    attribute_value(std::size_t) const override {
      return {};
    }

    std::string_view
    attribute_value(const qname&) const override {
      return {};
    }

    std::string_view
    text() const override {
      return {};
    }

    std::size_t
    depth() const override {
      return 0;
    }

    std::string_view
    namespace_uri_for_prefix(std::string_view) const override {
      return {};
    }

    std::size_t
    line() const override {
      return 0;
    }

    std::size_t
    column() const override {
      return 0;
    }

  private:
    qname name_;
  };

  const std::string small_doc =
      "<r xmlns:p=\"urn:p\" id=\"1\">\n  <a k=\"v\">t</a>\n  <p:x/>\n</r>";

} // namespace

// -- Error types ----------------------------------------------------------

TEST_CASE("validation_error compares by value", "[validation][error]") {
  const validation_error a{3, 4, "/r/a", "bad"};
  CHECK(a == validation_error{3, 4, "/r/a", "bad"});
  CHECK_FALSE(a == validation_error{3, 5, "/r/a", "bad"});
  CHECK_FALSE(a == validation_error{3, 4, "/r/b", "bad"});
  CHECK_FALSE(a == validation_error{2, 4, "/r/a", "bad"});
  CHECK_FALSE(a == validation_error{3, 4, "/r/a", "worse"});
  CHECK(validation_error{} == validation_error{0, 0, "", ""});
}

TEST_CASE("invalid_document carries the error and shows all its fields",
          "[validation][error]") {
  const validation_error e{12, 7, "/order/item[2]/@id", "The value is wrong."};
  const invalid_document ex(e);
  CHECK(ex.error() == e);
  const std::string what = ex.what();
  CHECK(what.find("12") != std::string::npos);
  CHECK(what.find('7') != std::string::npos);
  CHECK(what.find("/order/item[2]/@id") != std::string::npos);
  CHECK(what.find("The value is wrong.") != std::string::npos);
  const std::runtime_error& base = ex;
  CHECK(std::string(base.what()) == what);
}

TEST_CASE("throw_on_first_error throws invalid_document",
          "[validation][error]") {
  throw_on_first_error sink;
  const validation_error e{1, 2, "/r", "Stop."};
  try {
    sink.report(e);
    FAIL("report did not throw");
  } catch (const invalid_document& ex) { CHECK(ex.error() == e); }
}

TEST_CASE("collect_errors keeps the errors in order", "[validation][error]") {
  collect_errors sink;
  CHECK(sink.errors().empty());
  const validation_error e1{1, 0, "/r", "one"};
  const validation_error e2{2, 3, "/r/a", "two"};
  const validation_error e3{4, 5, "/r/b", "three"};
  sink.report(e1);
  sink.report(e2);
  sink.report(e3);
  REQUIRE(sink.errors().size() == 3);
  CHECK(sink.errors()[0] == e1);
  CHECK(sink.errors()[1] == e2);
  CHECK(sink.errors()[2] == e3);
}

namespace {

  rc::Gen<validation_error>
  gen_error() {
    return rc::gen::build<validation_error>(
        rc::gen::set(&validation_error::line,
                     rc::gen::arbitrary<std::size_t>()),
        rc::gen::set(&validation_error::column,
                     rc::gen::arbitrary<std::size_t>()),
        rc::gen::set(&validation_error::path,
                     rc::gen::arbitrary<std::string>()),
        rc::gen::set(&validation_error::message,
                     rc::gen::arbitrary<std::string>()));
  }

} // namespace

TEST_CASE("law: collect_errors keeps all errors in report order",
          "[validation][error][law]") {
  CHECK(rc::check("errors() equals the reported sequence", [] {
    const auto errors =
        *rc::gen::container<std::vector<validation_error>>(gen_error());
    RC_CLASSIFY(errors.empty(), "empty");
    RC_CLASSIFY(errors.size() == 1, "one");
    RC_CLASSIFY(errors.size() > 1, "many");
    collect_errors direct;
    collect_errors indirect;
    xb::validation::error_sink& via_interface = indirect;
    for (const auto& e : errors) {
      direct.report(e);
      via_interface.report(e);
    }
    RC_ASSERT(direct.errors() == errors);
    RC_ASSERT(indirect.errors() == errors);
  }));
}

TEST_CASE("law: throw_on_first_error throws invalid_document with the error",
          "[validation][error][law]") {
  CHECK(rc::check("error() equals the reported error", [] {
    const auto e = *gen_error();
    RC_LOG() << e.line << ' ' << e.column << " [" << e.path << "] ["
             << e.message << "]\n";
    throw_on_first_error sink;
    xb::validation::error_sink& as_sink = sink;
    bool threw = false;
    try {
      as_sink.report(e);
    } catch (const invalid_document& ex) {
      threw = true;
      RC_ASSERT(ex.error() == e);
    }
    RC_ASSERT(threw);
  }));
}

TEST_CASE("law: invalid_document::what() shows all fields",
          "[validation][error][law]") {
  CHECK(rc::check(
      "what() has the labelled position, the path and the message", [] {
        const auto e = *gen_error();
        RC_LOG() << e.line << ' ' << e.column << " [" << e.path << "] ["
                 << e.message << "]\n";
        const std::string what = invalid_document(e).what();
        const auto position = "line " + std::to_string(e.line) + ", column " +
                              std::to_string(e.column);
        RC_ASSERT(what.find(position) != std::string::npos);
        RC_ASSERT(what.find(e.path) != std::string::npos);
        RC_ASSERT(what.find(e.message) != std::string::npos);
      }));
}

TEST_CASE("the sinks work through the error_sink interface",
          "[validation][error]") {
  collect_errors collector;
  throw_on_first_error thrower;
  xb::validation::error_sink& a = collector;
  xb::validation::error_sink& b = thrower;
  a.report(validation_error{1, 1, "/", "m"});
  CHECK(collector.errors().size() == 1);
  CHECK_THROWS_AS(b.report(validation_error{}), invalid_document);
}

// -- validating_reader: examples -------------------------------------------

TEST_CASE("validating_reader forwards each accessor", "[validation][reader]") {
  xb::expat_reader inner(small_doc);
  recording_handler handler;
  validating_reader reader(inner, handler);

  REQUIRE(reader.read());
  CHECK(reader.node_type() == xml_node_type::start_element);
  CHECK(reader.name() == qname{"", "r"});
  CHECK(reader.attribute_count() == 1);
  CHECK(reader.attribute_name(0) == qname{"", "id"});
  CHECK(reader.attribute_value(0) == "1");
  CHECK(reader.attribute_value(qname{"", "id"}) == "1");
  CHECK(reader.attribute_value(qname{"", "none"}).empty());
  CHECK(reader.namespace_uri_for_prefix("p") == "urn:p");
  CHECK(reader.depth() == inner.depth());
  CHECK(reader.line() == 1);
  CHECK(reader.column() == inner.column());
}

TEST_CASE("the handler gets the events and one end call",
          "[validation][reader]") {
  xb::expat_reader plain(small_doc);
  const auto expected = drain(plain);

  xb::expat_reader inner(small_doc);
  recording_handler handler;
  validating_reader reader(inner, handler);
  CHECK(drain(reader) == expected);
  CHECK(handler.events == expected);
  CHECK(handler.end_calls == 1);
}

TEST_CASE("the handler sees the inner reader positioned at the event",
          "[validation][reader]") {
  struct position_handler final : document_handler {
    const xb::xml_reader* inner = nullptr;
    bool same_object = true;

    void
    on_event(const xb::xml_reader& r) override {
      same_object = same_object && (&r == inner);
    }

    void
    on_end_of_document() override {}
  };

  xb::expat_reader inner(small_doc);
  position_handler handler;
  handler.inner = &inner;
  validating_reader reader(inner, handler);
  drain(reader);
  CHECK(handler.same_object);
}

TEST_CASE("read after the end stays false and calls no handler",
          "[validation][reader]") {
  xb::expat_reader inner(small_doc);
  recording_handler handler;
  validating_reader reader(inner, handler);
  drain(reader);
  const auto count = handler.events.size();
  CHECK_FALSE(reader.read());
  CHECK_FALSE(reader.read());
  CHECK(handler.events.size() == count);
  CHECK(handler.end_calls == 1);
}

TEST_CASE("an exception from on_event leaves read()", "[validation][reader]") {
  xb::expat_reader inner(small_doc);
  throwing_handler handler(2);
  validating_reader reader(inner, handler);
  CHECK(reader.read());
  CHECK(reader.read());
  CHECK_THROWS_AS(reader.read(), std::logic_error);
  CHECK(reader.read()); // The next read continues at the next event.
}

TEST_CASE("an exception from on_end_of_document leaves read()",
          "[validation][reader]") {
  xb::expat_reader inner("<r/>");
  throwing_handler handler(1000, /*throw_at_end=*/true);
  validating_reader reader(inner, handler);
  CHECK(reader.read());
  CHECK(reader.read());
  CHECK_THROWS_AS(reader.read(), std::logic_error);
  CHECK(handler.end_calls == 1);
  // The reader has ended.  It does not call the handler a second time.
  CHECK_FALSE(reader.read());
  CHECK(handler.end_calls == 1);
}

TEST_CASE(
    "a parse error in the inner reader leaves read() and skips the end call",
    "[validation][reader]") {
  failing_reader inner;
  recording_handler handler;
  validating_reader reader(inner, handler);
  CHECK_THROWS_AS(reader.read(), std::runtime_error);
  CHECK(handler.events.empty());
  CHECK(handler.end_calls == 0);
}

TEST_CASE("the xml_io helpers work through the decorator",
          "[validation][reader]") {
  xb::expat_reader inner("<r>one<a>two</a>three</r>");
  recording_handler handler;
  validating_reader reader(inner, handler);
  REQUIRE(reader.read());
  CHECK(xb::read_text(reader) == "onetwothree");
  CHECK_FALSE(reader.read());
  CHECK(handler.end_calls == 1);
}

// -- validating_reader: laws ------------------------------------------------

TEST_CASE("law: the decorator is transparent", "[validation][reader][law]") {
  CHECK(rc::check("same events as a plain reader", [] {
    const auto doc = *gen_document();
    RC_LOG() << doc << '\n';
    classify_document(doc);
    xb::expat_reader plain(doc);
    xb::expat_reader inner(doc);
    recording_handler handler;
    validating_reader decorated(inner, handler);
    RC_ASSERT(drain(decorated) == drain(plain));
  }));
}

TEST_CASE("law: the handler sees the same events and one end",
          "[validation][reader][law]") {
  CHECK(rc::check("handler log equals the plain sequence", [] {
    const auto doc = *gen_document();
    RC_LOG() << doc << '\n';
    classify_document(doc);
    xb::expat_reader plain(doc);
    const auto expected = drain(plain);

    xb::expat_reader inner(doc);
    recording_handler handler;
    validating_reader decorated(inner, handler);
    std::size_t reads = 0;
    while (decorated.read())
      ++reads;
    RC_ASSERT(handler.events == expected);
    RC_ASSERT(reads == expected.size());
    RC_ASSERT(handler.end_calls == 1);

    // After the end: false again, and no more calls.
    const auto extra = *rc::gen::inRange<int>(1, 4);
    for (int i = 0; i < extra; ++i)
      RC_ASSERT(!decorated.read());
    RC_ASSERT(handler.events == expected);
    RC_ASSERT(handler.end_calls == 1);
  }));
}

TEST_CASE("law: read_text gives the same result through the decorator",
          "[validation][reader][law]") {
  CHECK(rc::check("read_text and the rest of the events", [] {
    const auto doc = *gen_document();
    RC_LOG() << doc << '\n';
    classify_document(doc);
    const auto n = *rc::gen::inRange<std::size_t>(0, 6);

    xb::expat_reader plain(doc);
    xb::expat_reader inner(doc);
    recording_handler handler;
    validating_reader decorated(inner, handler);
    RC_ASSERT(advance_to_start(plain, n) == advance_to_start(decorated, n));
    const auto text_plain = xb::read_text(plain);
    const auto text_decorated = xb::read_text(decorated);
    RC_ASSERT(text_plain == text_decorated);
    RC_ASSERT(drain(plain) == drain(decorated));
  }));
}

TEST_CASE("law: skip_element gives the same result through the decorator",
          "[validation][reader][law]") {
  CHECK(rc::check("skip_element and the rest of the events", [] {
    const auto doc = *gen_document();
    RC_LOG() << doc << '\n';
    classify_document(doc);
    const auto n = *rc::gen::inRange<std::size_t>(0, 6);

    xb::expat_reader plain(doc);
    xb::expat_reader inner(doc);
    recording_handler handler;
    validating_reader decorated(inner, handler);
    RC_ASSERT(advance_to_start(plain, n) == advance_to_start(decorated, n));
    xb::skip_element(plain);
    xb::skip_element(decorated);
    RC_ASSERT(snapshot(plain) == snapshot(decorated));
    RC_ASSERT(drain(plain) == drain(decorated));
  }));
}

TEST_CASE("law: an exception from the handler leaves read() at the same event",
          "[validation][reader][law]") {
  CHECK(rc::check("the throw point decides when read() throws", [] {
    const auto doc = *gen_document();
    RC_LOG() << doc << '\n';
    xb::expat_reader plain(doc);
    const auto total = drain(plain).size();
    const auto at = *rc::gen::inRange<std::size_t>(0, total + 2);

    xb::expat_reader inner(doc);
    throwing_handler handler(at);
    validating_reader decorated(inner, handler);
    std::size_t good_reads = 0;
    bool threw = false;
    try {
      while (decorated.read())
        ++good_reads;
    } catch (const std::logic_error&) { threw = true; }
    RC_ASSERT(threw == (at < total));
    RC_ASSERT(good_reads == std::min(at, total));
  }));
}
