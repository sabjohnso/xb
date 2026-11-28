#pragma once

// A name that a wildcard accepts (internal header).
//
// The validator makes the text of "Expected: ..." for an error.  It must say
// when a wildcard can come next, and the content model answers only for a
// name: first_matches(model, name) lists the leaves of the first position
// that accept `name`.  A witness of a wildcard is such a name.  So the
// validator asks the model for the witness, and it sees whether the leaf of
// the wildcard is in the first position.
//
// Meaning.  witness_of(test, wc, home) is a name that `test` matches, or no
// value when no candidate matches.  The candidates have one local name, and
// they differ in the namespace.  The namespaces are, in this order: the
// namespaces that the wildcard lists (but not the tokens that start with
// "##"), the namespace of its schema, no namespace, and a fresh namespace.
//   - The local name is "witness", with "_" added until no name in
//     notQName has it.
//   - The fresh namespace is "urn:xb:witness", with "x" added until it is
//     not in the list of namespaces, not in notNamespace, and not the
//     namespace of the schema.
// A notQName has a finite list of names, and the local name is not in it.
// So a notQName cannot hide a wildcard.  The fresh namespace is accepted by
// each wildcard that is not enumerated.
//
// Laws (test/unit/validation_validator_test.cpp checks them with a reference
// that does not use name_test):
//   - When witness_of(t, ...) has a value n, then t.matches(n) is true.
//   - witness_of() has a value exactly when the wildcard accepts a name.
//     Only an enumerated wildcard whose namespaces are all excluded accepts
//     no name.
//   - The namespace of the witness is the first namespace of
//     witness_namespaces() that the wildcard allows.

#include <xb/qname.hpp>
#include <xb/validation/name_test.hpp>
#include <xb/wildcard.hpp>

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace xb::validation::detail {

  /// The text `base`, with `filler` added until `taken` is false for it.
  template <typename Taken>
  std::string
  made_fresh(std::string base, char filler, Taken taken) {
    while (taken(base)) {
      base.push_back(filler);
    }
    return base;
  }

  /// A namespace that is not in the lists of `wc` and is not `home`.
  inline std::string
  fresh_witness_namespace(const wildcard& wc, const std::string& home) {
    const auto in = [](const std::vector<std::string>& list,
                       const std::string& uri) {
      return std::find(list.begin(), list.end(), uri) != list.end();
    };
    return made_fresh("urn:xb:witness", 'x', [&](const std::string& uri) {
      return uri == home || in(wc.namespaces, uri) ||
             in(wc.except_namespaces, uri);
    });
  }

  /// A local name that no name in the notQName list of `wc` has.
  inline std::string
  fresh_witness_local_name(const wildcard& wc) {
    return made_fresh("witness", '_', [&](const std::string& local) {
      return std::any_of(
          wc.except_names.begin(), wc.except_names.end(),
          [&](const qname& name) { return name.local_name() == local; });
    });
  }

  /// The namespaces that can hold a name that the wildcard `wc` accepts.
  inline std::vector<std::string>
  witness_namespaces(const wildcard& wc, const std::string& home) {
    std::vector<std::string> uris;
    std::copy_if(
        wc.namespaces.begin(), wc.namespaces.end(), std::back_inserter(uris),
        [](const std::string& uri) { return uri.rfind("##", 0) != 0; });
    uris.push_back(home);
    uris.emplace_back();
    uris.push_back(fresh_witness_namespace(wc, home));
    return uris;
  }

  /// A name that `test` matches, or no value.  See the top of the file.
  inline std::optional<qname>
  witness_of(const name_test& test, const wildcard& wc,
             const std::string& home) {
    const auto uris = witness_namespaces(wc, home);
    const auto local = fresh_witness_local_name(wc);
    const auto found =
        std::find_if(uris.begin(), uris.end(), [&](const std::string& uri) {
          return test.matches(qname(uri, local));
        });
    if (found != uris.end()) {
      return qname(*found, local);
    } else {
      return std::nullopt;
    }
  }

} // namespace xb::validation::detail
