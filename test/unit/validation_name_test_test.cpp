// Tests for xb::validation::name_test.
//
// The example tests state the meaning of each constructor.  The property
// tests state the laws of the header.  Each law compares name_test with a
// plain reference: a list of namespaces and a list of names, searched with
// std::find.

#include <xb/validation/name_test.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

using xb::qname;
using xb::validation::name_test;

namespace {

  // Each property runs 300 cases unless RC_PARAMS in the environment says
  // otherwise.
  [[maybe_unused]] const bool rapidcheck_defaults_set = [] {
    ::setenv("RC_PARAMS", "max_success=300", /*overwrite=*/0);
    return true;
  }();

  // -- Pools of names -------------------------------------------------------
  //
  // The generated tests use only the namespaces and local names below, so
  // that a name is often a member of a list and often a near miss (same
  // local name, other namespace).  "urn:fresh" and "fresh" are never in a
  // generated list.  They stand for all the other names.

  const std::vector<std::string> pool_namespaces{"", "urn:a", "urn:b"};
  const std::vector<std::string> pool_locals{"x", "y", "z"};

  std::vector<qname>
  candidate_names() {
    std::vector<qname> names;
    auto namespaces = pool_namespaces;
    namespaces.push_back("urn:fresh");
    auto locals = pool_locals;
    locals.push_back("fresh");
    for (const auto& ns : namespaces)
      for (const auto& local : locals)
        names.emplace_back(ns, local);
    return names;
  }

  bool
  contains(const std::vector<std::string>& list, const std::string& item) {
    return std::find(list.begin(), list.end(), item) != list.end();
  }

  bool
  contains(const std::vector<qname>& list, const qname& item) {
    return std::find(list.begin(), list.end(), item) != list.end();
  }

  std::string
  describe(const std::vector<std::string>& list) {
    std::string out = "[";
    for (const auto& s : list)
      out += " '" + s + "'";
    return out + " ]";
  }

  std::string
  describe(const qname& n) {
    return "{" + n.namespace_uri() + "}" + n.local_name();
  }

  std::string
  describe(const std::vector<qname>& list) {
    std::string out = "[";
    for (const auto& n : list)
      out += " " + describe(n);
    return out + " ]";
  }

  // -- Generators -----------------------------------------------------------

  rc::Gen<qname>
  gen_name() {
    return rc::gen::apply(
        [](const std::string& ns, const std::string& local) {
          return qname{ns, local};
        },
        rc::gen::elementOf(pool_namespaces), rc::gen::elementOf(pool_locals));
  }

  // A name from the pool, or a name outside it.
  rc::Gen<qname>
  gen_probe() {
    return rc::gen::elementOf(candidate_names());
  }

  rc::Gen<std::vector<std::string>>
  gen_namespace_list() {
    return rc::gen::resize(4, rc::gen::container<std::vector<std::string>>(
                                  rc::gen::elementOf(pool_namespaces)));
  }

  rc::Gen<std::vector<qname>>
  gen_name_list() {
    return rc::gen::resize(4,
                           rc::gen::container<std::vector<qname>>(gen_name()));
  }

  // A test of any form, with or without excluded names.
  rc::Gen<name_test>
  gen_test() {
    auto base = rc::gen::oneOf(
        rc::gen::map(gen_name(), [](qname n) { return name_test::exactly(n); }),
        rc::gen::just(name_test::any_namespace()),
        rc::gen::map(gen_namespace_list(),
                     [](std::vector<std::string> s) {
                       return name_test::in_namespaces(std::move(s));
                     }),
        rc::gen::map(gen_namespace_list(), [](std::vector<std::string> s) {
          return name_test::not_in_namespaces(std::move(s));
        }));
    return rc::gen::apply(
        [](const name_test& t, const std::vector<qname>& excluded, bool use) {
          return use ? t.excluding(excluded) : t;
        },
        base, gen_name_list(), rc::gen::arbitrary<bool>());
  }

} // namespace

// -- Examples -------------------------------------------------------------

TEST_CASE("name_test: exactly matches its own name only", "[validation]") {
  const auto t = name_test::exactly(qname{"urn:a", "x"});
  CHECK(t.is_exact());
  CHECK(t.matches(qname{"urn:a", "x"}));
  CHECK_FALSE(t.matches(qname{"urn:b", "x"}));
  CHECK_FALSE(t.matches(qname{"urn:a", "y"}));
}

TEST_CASE("name_test: any_namespace matches every name", "[validation]") {
  const auto t = name_test::any_namespace();
  CHECK_FALSE(t.is_exact());
  CHECK(t.matches(qname{"", "x"}));
  CHECK(t.matches(qname{"urn:a", "y"}));
}

TEST_CASE("name_test: in_namespaces matches the listed namespaces",
          "[validation]") {
  const auto t = name_test::in_namespaces({"urn:a", ""});
  CHECK_FALSE(t.is_exact());
  CHECK(t.matches(qname{"urn:a", "x"}));
  CHECK(t.matches(qname{"", "x"}));
  CHECK_FALSE(t.matches(qname{"urn:b", "x"}));
}

TEST_CASE("name_test: an empty string in a list means no namespace",
          "[validation]") {
  CHECK(name_test::in_namespaces({""}).matches(qname{"", "x"}));
  CHECK_FALSE(name_test::in_namespaces({"urn:a"}).matches(qname{"", "x"}));
}

TEST_CASE("name_test: not_in_namespaces is the complement of the list",
          "[validation]") {
  // ##other in a schema with target namespace urn:a.
  const auto other = name_test::not_in_namespaces({"urn:a", ""});
  CHECK(other.matches(qname{"urn:b", "x"}));
  CHECK_FALSE(other.matches(qname{"urn:a", "x"}));
  CHECK_FALSE(other.matches(qname{"", "x"}));
}

TEST_CASE("name_test: excluding removes the listed names only",
          "[validation]") {
  const auto t = name_test::any_namespace().excluding({qname{"urn:a", "x"}});
  CHECK_FALSE(t.matches(qname{"urn:a", "x"}));
  CHECK(t.matches(qname{"urn:a", "y"}));
  CHECK(t.matches(qname{"urn:b", "x"}));
}

TEST_CASE("name_test: excluding the one name of an exact test leaves nothing",
          "[validation]") {
  const auto n = qname{"urn:a", "x"};
  CHECK(name_test::exactly(n).excluding({n}).matches_nothing());
  CHECK_FALSE(name_test::exactly(n).matches_nothing());
}

TEST_CASE("name_test: an empty namespace list matches nothing",
          "[validation]") {
  CHECK(name_test::in_namespaces({}).matches_nothing());
  CHECK_FALSE(name_test::in_namespaces({}).matches(qname{"", "x"}));
  CHECK_FALSE(name_test::not_in_namespaces({}).matches_nothing());
  CHECK(name_test::not_in_namespaces({}).matches(qname{"urn:a", "x"}));
}

TEST_CASE("name_test: equality is structural", "[validation]") {
  const auto x = qname{"", "x"};
  CHECK(name_test::exactly(x) == name_test::exactly(x));
  CHECK_FALSE(name_test::exactly(x) == name_test::any_namespace());
  CHECK_FALSE(name_test::in_namespaces({"urn:a"}) ==
              name_test::not_in_namespaces({"urn:a"}));
  CHECK(name_test::in_namespaces({"urn:a", "urn:b"}) ==
        name_test::in_namespaces({"urn:b", "urn:a", "urn:a"}));
  CHECK_FALSE(name_test::any_namespace() ==
              name_test::any_namespace().excluding({x}));
}

// -- Laws -----------------------------------------------------------------

TEST_CASE("name_test law: exactly(n) matches x if and only if x is n",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto n = *gen_name();
    const auto x = *gen_probe();
    RC_LOG() << "n: " << describe(n) << " x: " << describe(x) << "\n";
    RC_CLASSIFY(x == n, "same name");
    RC_ASSERT(name_test::exactly(n).matches(x) == (x == n));
    RC_ASSERT(name_test::exactly(n).is_exact());
  }));
}

TEST_CASE("name_test law: any_namespace matches every name",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto x = *gen_probe();
    RC_ASSERT(name_test::any_namespace().matches(x));
  }));
}

TEST_CASE("name_test law: in_namespaces(S) matches x if and only if the "
          "namespace of x is in S",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto s = *gen_namespace_list();
    const auto x = *gen_probe();
    RC_LOG() << "S: " << describe(s) << " x: " << describe(x) << "\n";
    const bool member = contains(s, x.namespace_uri());
    RC_CLASSIFY(member, "namespace in S");
    RC_ASSERT(name_test::in_namespaces(s).matches(x) == member);
  }));
}

TEST_CASE("name_test law: not_in_namespaces(S) matches x if and only if the "
          "namespace of x is not in S",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto s = *gen_namespace_list();
    const auto x = *gen_probe();
    RC_LOG() << "S: " << describe(s) << " x: " << describe(x) << "\n";
    const bool member = contains(s, x.namespace_uri());
    RC_CLASSIFY(member, "namespace in S");
    RC_ASSERT(name_test::not_in_namespaces(s).matches(x) == !member);
  }));
}

TEST_CASE("name_test law: excluding only removes names",
          "[validation][property]") {
  // t.excluding(N).matches(x) == (t.matches(x) and x is not in N)
  CHECK(rc::check([] {
    const auto t = *gen_test();
    const auto excluded = *gen_name_list();
    const auto x = *gen_probe();
    RC_LOG() << "N: " << describe(excluded) << " x: " << describe(x) << "\n";
    const bool listed = contains(excluded, x);
    RC_CLASSIFY(listed, "x excluded");
    RC_CLASSIFY(t.matches(x), "t matches x");
    const auto narrowed = t.excluding(excluded);
    RC_ASSERT(narrowed.matches(x) == (t.matches(x) && !listed));
    if (narrowed.matches(x)) RC_ASSERT(t.matches(x));
  }));
}

TEST_CASE("name_test: excluding keeps the form of the test", "[validation]") {
  const auto x = qname{"", "x"};
  const auto y = qname{"", "y"};
  CHECK(name_test::exactly(x).excluding({y}).is_exact());
  CHECK(name_test::exactly(x).excluding({x}).is_exact());
  CHECK_FALSE(name_test::any_namespace().excluding({x}).is_exact());
  CHECK_FALSE(name_test::in_namespaces({""}).excluding({x}).is_exact());
  CHECK_FALSE(name_test::not_in_namespaces({""}).excluding({x}).is_exact());
}

TEST_CASE("name_test law: is_exact is true exactly for an exact test, also "
          "after excluding",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto t = *gen_test();
    const auto excluded = *gen_name_list();
    RC_CLASSIFY(t.is_exact(), "exact");
    RC_ASSERT(t.excluding(excluded).is_exact() == t.is_exact());
    RC_ASSERT(name_test::exactly(*gen_name()).excluding(excluded).is_exact());
    RC_ASSERT(!name_test::any_namespace().excluding(excluded).is_exact());
    RC_ASSERT(!name_test::in_namespaces(*gen_namespace_list())
                   .excluding(excluded)
                   .is_exact());
    RC_ASSERT(!name_test::not_in_namespaces(*gen_namespace_list())
                   .excluding(excluded)
                   .is_exact());
  }));
}

TEST_CASE("name_test law: two exclusions are one exclusion of both lists",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto t = *gen_test();
    const auto first = *gen_name_list();
    const auto second = *gen_name_list();
    auto both = first;
    both.insert(both.end(), second.begin(), second.end());
    RC_ASSERT(t.excluding(first).excluding(second) == t.excluding(both));
  }));
}

TEST_CASE("name_test law: the order and the repeats in a list do not matter",
          "[validation][property]") {
  CHECK(rc::check([] {
    auto s = *gen_namespace_list();
    auto doubled = s;
    doubled.insert(doubled.end(), s.begin(), s.end());
    std::reverse(doubled.begin(), doubled.end());
    RC_ASSERT(name_test::in_namespaces(s) == name_test::in_namespaces(doubled));
    RC_ASSERT(name_test::not_in_namespaces(s) ==
              name_test::not_in_namespaces(doubled));
    RC_ASSERT(
        !(name_test::in_namespaces(s) == name_test::not_in_namespaces(s)));
  }));
}

TEST_CASE("name_test law: equal tests match the same names",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_test();
    const auto b = *gen_test();
    const bool equal = a == b;
    RC_CLASSIFY(equal, "equal");
    RC_ASSERT(a == a);
    RC_ASSERT((a == b) == (b == a));
    if (equal)
      for (const auto& x : candidate_names())
        RC_ASSERT(a.matches(x) == b.matches(x));
  }));
}

TEST_CASE("name_test law: matches_nothing is the absence of any matching name",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto t = *gen_test();
    const auto names = candidate_names();
    const bool any_match =
        std::any_of(names.begin(), names.end(),
                    [&](const qname& x) { return t.matches(x); });
    RC_CLASSIFY(!any_match, "matches nothing");
    RC_ASSERT(t.matches_nothing() == !any_match);
  }));
}
