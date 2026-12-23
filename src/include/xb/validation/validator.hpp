#pragma once

/// @file
/// The event validator for elements and attributes.
///
/// A validator checks one document against a grammar.  It receives the
/// events of the document through a document_handler (a validating_reader
/// calls it), and it reports each problem to an error_sink.
///
/// Laws (in the xb source tree, test/unit/validation_validator_test.cpp
/// checks them):
///   - Soundness and completeness on the generated documents: a document of
///     the language of the schema gives no error, and a document with one
///     mutation (a missing child, a duplicate child, two swapped children,
///     an undeclared attribute or element, a value outside its type, a
///     missing attribute) gives at least one error.
///   - validate(r, g, e) reports the same errors as a validator behind a
///     validating_reader over r.  The binding function that reads the
///     validating_reader does not change the errors.
///   - A problem is reported one time.  After an unexpected element the
///     validator skips its subtree, and the siblings continue from the
///     state before it.
///   - The path of an error: the root step is the name ("/order"); each
///     later element step has the 1-based position among the siblings with
///     the same name ("/order/item[2]"); an attribute step is "@name".  A
///     name in a namespace is written {uri}local.  A name in no namespace
///     is written local.
///   - A path of the open element with more than 16 steps shows the first 8
///     steps, "/...", and the last 8 steps ("/a/a[1]/.../a[1]/a[1]").  The
///     step of a child or of an attribute comes after them.  So an error
///     costs the same at each depth.
///   - An error has the line and the column of the event that shows it.  An
///     incomplete element is reported at its end tag.  An IDREF without an
///     ID is reported at the end of the document, with the position of the
///     first IDREF to this ID.
///   - An ID that no element has gives one error, however many IDREF values
///     (or words of an IDREFS value) name it.  The errors come in the order
///     of the first references.
///   - Precedence of a leaf in a content model.  A child goes to the first
///     leaf that can take it: an element declaration before a wildcard, and
///     a wildcard of the content model before the wildcard of the open
///     content.  The content model then follows that leaf only.  So
///     (xs:any?, a) does not accept a second a, and an element that the
///     content model can take does not go to the open content.
///   - xsi:nil.  An element that is not nillable has no xsi:nil, also not
///     with the value false.
///   - An element with a fixed value and mixed content has no child elements,
///     and its text is empty or equal to the fixed value (as a string).
///
/// Cost.  A document without a validator pays nothing: the readers do not
/// know the validator.  The validator keeps its buffers (the frames of the
/// open elements) between events.  A content-model step may allocate.
///   - A child costs O(1) for the count among its siblings (a hash table for
///     an element with many different child names).
///   - The size of the content-model state of one element has a limit (by
///   default 16
///     times the size of the model of its type, and 4096 more).  A document
///     that makes the state larger gets one error ("The content model of this
///     element is too complex."), and the validator skips the children of
///     the element and does not check its content.  The work for each child
///     is then at most the size of this limit.
///
/// Assertions and identity constraints retain the selected element subtree
/// until its end tag. See grammar.hpp for the supported XPath expressions.
///
/// A validator is for one document, and it is not thread-safe.  It keeps a
/// copy of the grammar, so the grammar can go out of scope first.

#include <xb/validation/document_handler.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/validation_error.hpp>
#include <xb/xml_reader.hpp>

#include <functional>
#include <memory>

namespace xb::validation {

  class validator final : public document_handler {
  public:
    /// `errors` must live longer than the validator.
    validator(const grammar& g, error_sink& errors);
    /// Called synchronously for each valid attribute or simple element
    /// value, including supplied element defaults. A null name denotes
    /// element content. The arguments are borrowed for the call only.
    using value_observer =
        std::function<void(const simple_type_checker&, const qname*,
                           std::string_view, const namespace_resolver&)>;
    validator(const grammar& g, error_sink& errors, value_observer observe);

    /// Whether whitespace in the current element is structural.
    bool
    element_only() const;

    ~validator() override;

    validator(const validator&) = delete;
    validator&
    operator=(const validator&) = delete;

    void
    on_event(const xml_reader& event) override;

    void
    on_end_of_document() override;

  private:
    class state;

    std::unique_ptr<state> state_;
  };

  /// Reads the whole document from `reader`, and reports each error to
  /// `errors`.
  void
  validate(xml_reader& reader, const grammar& g, error_sink& errors);

} // namespace xb::validation
