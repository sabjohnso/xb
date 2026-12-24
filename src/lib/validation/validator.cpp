#include "../dtd_rules.hpp"
#include <xb/validation/validator.hpp>

#include "common_names.hpp"
#include "counter_table.hpp"
#include "grammar_model.hpp"
#include "id_table.hpp"
#include "instance_rules.hpp"
#include "path_builder.hpp"

#include <xb/validation/validating_reader.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace xb::validation {

  namespace {

    using namespace detail;

    bool
    only_white_space(std::string_view text) {
      return std::all_of(text.begin(), text.end(), is_white_space);
    }

    std::vector<std::string_view>
    words(std::string_view text) {
      std::vector<std::string_view> out;
      while (!(text = trimmed(text)).empty()) {
        const auto end = std::find_if(text.begin(), text.end(), is_white_space);
        const auto length = std::size_t(end - text.begin());
        out.push_back(text.substr(0, length));
        text.remove_prefix(length);
      }
      return out;
    }

    const qname xsi_type_name(xsi_namespace, "type");

    // The four attributes of the instance namespace that every element
    // may have.
    bool
    is_xsi(const qname& name) {
      const auto& local = name.local_name();
      return name.namespace_uri() == xsi_namespace &&
             (local == "type" || local == "nil" || local == "schemaLocation" ||
              local == "noNamespaceSchemaLocation");
    }

    std::string
    quoted(std::string_view text) {
      return '\'' + std::string(text) + '\'';
    }

    // An element that is open.  The validator reuses the frames, so that
    // the strings and the vectors keep their memory between elements.  (The
    // name and the position of the element are in the path_builder.)
    struct frame {
      subtree* node = nullptr;
      const element_rule* element = nullptr;
      const dtd::rules* dtd_rules = nullptr;
      const type_rule* type = nullptr;
      content_model state = content_model::epsilon();
      /// The largest size that `state` may have (state_size_limit).
      std::size_t state_limit = 0;
      std::string text; ///< The text of a simple value.
      bool text_reported = false;
      bool nil = false;
      bool has_children = false;
      /// The content model was too complex.  The rest of the children are
      /// skipped, and the content is not checked.
      bool model_failed = false;
      /// The children so far, by name id (the names that the grammar knows).
      counter_table<std::size_t> known_counts;
      /// The same for the children whose name the grammar does not know.
      counter_table<qname> unknown_counts;
      std::vector<char> seen; ///< For each allowed attribute.
    };

  } // namespace

  class validator::state {
  public:
    state(const grammar& g, error_sink& errors, value_observer observe)
        : grammar_(g), impl_(grammar_access::compiled(g)), errors_(errors),
          observe_(std::move(observe)) {}

    bool
    element_only() const {
      if (skip_depth_ != 0 || used_ == 0) return false;
      const auto* type = frames_[used_ - 1].type;
      return type && type->value == none && !type->text_allowed;
    }

    void
    on_event(const xml_reader& event) {
      switch (event.node_type()) {
        case xml_node_type::start_element:
          start(event);
          break;
        case xml_node_type::end_element:
          end(event);
          break;
        case xml_node_type::characters:
          characters(event);
          break;
      }
    }

    void
    on_end_of_document() {
      for (const auto& reference : ids_.unresolved()) {
        errors_.report(validation_error{
            reference.line, reference.column, reference.path,
            "No element has the ID " + quoted(reference.id) + "."});
      }
    }

  private:
    // -- Errors -----------------------------------------------------------

    void
    report(const xml_reader& at, std::string path, std::string message) {
      errors_.report(validation_error{at.line(), at.column(), std::move(path),
                                      std::move(message)});
    }

    std::string
    current_path() const {
      return path_.current();
    }

    std::string
    attribute_path(const qname& name) const {
      return path_.attribute(name);
    }

    // The path of the value in the open element: the attribute, or the
    // element when `attribute` is null.
    std::string
    value_path(const qname* attribute) const {
      return attribute != nullptr ? attribute_path(*attribute) : current_path();
    }

    // -- The text of "Expected" -----------------------------------------------

    static std::string
    joined(const std::vector<std::string>& names) {
      std::string text;
      for (const auto& name : names) {
        text += text.empty() ? name : ", " + name;
      }
      return text;
    }

    // What can come next, as text: the names, then the wildcard.
    std::string
    expected_text(const type_rule& type, const content_model& model) const {
      // Derivatives can reorder alternatives. Report them in schema order.
      const auto leaves = first_leaves(model);
      const std::unordered_set<content_model::leaf_id> first(leaves.begin(),
                                                             leaves.end());
      std::vector<std::string> names;
      std::unordered_set<qname> listed;
      bool wildcard = false;
      for (const auto id : type.leaves) {
        if (!first.contains(id)) continue;
        const auto& entry = impl_.particles[id];
        if (entry.is_wildcard) {
          wildcard |= entry.witness.has_value();
        } else {
          const auto& name = impl_.elements[entry.element].name;
          if (listed.insert(name).second) names.push_back(describe(name));
        }
      }
      const std::string wildcard_text = "an element that the wildcard allows";
      if (!names.empty() && wildcard) {
        return "Expected: " + joined(names) + ", or " + wildcard_text + ".";
      } else if (!names.empty()) {
        return "Expected: " + joined(names) + ".";
      } else if (wildcard) {
        return "Expected: " + wildcard_text + ".";
      } else {
        return "No element is allowed here.";
      }
    }

    // -- Frames -----------------------------------------------------------

    frame&
    top() {
      return frames_[used_ - 1];
    }

    // Gives the open element the type with the index `type`.
    void
    use_type(frame& f, std::size_t type) {
      f.type = &impl_.types[type];
      f.state = f.type->model;
      f.state_limit = state_size_limit(size(f.type->model), impl_.options);
    }

    frame&
    push_frame(const xml_reader& at, const element_rule& element,
               std::size_t position, std::size_t type) {
      if (used_ == frames_.size()) frames_.emplace_back();
      frame& f = frames_[used_++];
      path_.push(at.name(), position);
      f.element = &element;
      if (!impl_.dtd_elements.empty()) {
        const auto rules = impl_.dtd_elements.find(at.name());
        f.dtd_rules =
            rules == impl_.dtd_elements.end() ? nullptr : rules->second.get();
      }
      use_type(f, type);
      f.text.clear();
      f.text_reported = false;
      f.nil = false;
      f.has_children = false;
      f.model_failed = false;
      f.known_counts.clear();
      f.unknown_counts.clear();
      return f;
    }

    // Closes the top frame.
    void
    pop_frame() {
      path_.pop();
      --used_;
    }

    // Counts a child of `parent`, and returns its position among the
    // siblings with the same name.
    std::size_t
    count_child(frame& parent, const qname& name) const {
      const auto known = impl_.name_ids.find(name);
      if (known != impl_.name_ids.end()) {
        return parent.known_counts.bump(known->second);
      } else {
        return parent.unknown_counts.bump(name);
      }
    }

    // -- Start of an element ----------------------------------------------

    void
    start(const xml_reader& event) {
      if (skip_depth_ > 0) {
        ++skip_depth_;
      } else if (used_ == 0) {
        start_root(event);
      } else {
        start_child(event);
      }
    }

    // Reports a problem with an element that is not open, and skips it.
    void
    reject_child(const xml_reader& event, std::size_t position,
                 std::string message) {
      report(event, path_.child(event.name(), position), std::move(message));
      skip_depth_ = 1;
    }

    void
    start_root(const xml_reader& event) {
      const auto found = impl_.global_elements.find(event.name());
      if (found != impl_.global_elements.end()) {
        open(event, impl_.elements[found->second], 1);
      } else {
        reject_child(event, 1, "The element is not declared.");
      }
    }

    void
    start_child(const xml_reader& event) {
      frame& parent = top();
      parent.has_children = true;
      if (!parent.model_failed) {
        start_counted_child(event, parent);
      } else {
        // The content model of the parent was too complex.  The error is
        // reported, and the children are skipped.
        skip_depth_ = 1;
      }
    }

    void
    start_counted_child(const xml_reader& event, frame& parent) {
      const std::size_t position = count_child(parent, event.name());
      if (parent.dtd_rules && !parent.dtd_rules->kinds.contains(event.name())) {
        reject_child(event, position,
                     "The element is not declared in the DTD.");
      } else if (parent.nil) {
        reject_child(event, position,
                     "Child elements are not allowed in a nil element.");
      } else if (parent.type->children_allowed) {
        match_child(event, parent, position);
      } else {
        reject_child(event, position, "Child elements are not allowed here.");
      }
    }

    // The child goes to the first leaf that matches: an element declaration
    // wins over a wildcard.  The content model then follows that leaf only,
    // so that the other leaves that match the name do not take the child
    // too.
    void
    match_child(const xml_reader& event, frame& parent, std::size_t position) {
      const auto id = first_match(parent.state, event.name());
      if (id.has_value()) {
        follow_leaf(event, parent, *id, position);
      } else {
        reject_child(event, position,
                     "Unexpected element " + describe(event.name()) + ". " +
                         expected_text(*parent.type, parent.state));
      }
    }

    void
    follow_leaf(const xml_reader& event, frame& parent, std::size_t leaf,
                std::size_t position) {
      auto next = derive_through_bounded(parent.state, event.name(), leaf,
                                         parent.state_limit);
      if (next.has_value()) {
        parent.state = std::move(*next);
        enter(event, impl_.particles[leaf], position);
      } else {
        parent.model_failed = true;
        skip_depth_ = 1;
        report(event, current_path(),
               "The content model of this element is too complex.");
      }
    }

    void
    enter(const xml_reader& event, const particle_entry& entry,
          std::size_t position) {
      if (!entry.is_wildcard) {
        open(event, impl_.elements[entry.element], position);
      } else {
        enter_wildcard(event, entry.process, position);
      }
    }

    void
    enter_wildcard(const xml_reader& event, process_contents process,
                   std::size_t position) {
      const auto found = impl_.global_elements.find(event.name());
      if (process != process_contents::skip &&
          found != impl_.global_elements.end()) {
        open(event, impl_.elements[found->second], position);
      } else if (process == process_contents::strict) {
        reject_child(event, position, "The element is not declared.");
      } else if (process == process_contents::lax) {
        // Lax: the element has no declaration, but its children and its
        // attributes can have one.
        open(event, impl_.elements[impl_.lax_element], position);
      } else {
        skip_depth_ = 1;
      }
    }

    void
    open(const xml_reader& event, const element_rule& element,
         std::size_t position) {
      if (!element.is_abstract) {
        const std::size_t selected = selected_type(element, event);
        frame& f = push_frame(event, element, position, selected);
        if (choose_type(event, f, selected)) {
          f.node = nullptr;
          if (!nodes_.empty() || !element.identities.empty() ||
              !f.type->assertions.empty()) {
            f.node = &nodes_.emplace_back(event);
            if (used_ > 1 && frames_[used_ - 2].node)
              frames_[used_ - 2].node->children.push_back(f.node);
          }
          check_attributes(event);
        } else {
          pop_frame();
          skip_depth_ = 1;
        }
      } else {
        reject_child(event, position, "The element is abstract.");
      }
    }

    // -- The type of an element -------------------------------------------

    // Applies xsi:type, and checks that the type is not abstract.  `selected`
    // is the type that the declaration gives (see selected_type).  Returns
    // false when xsi:type is not valid.  The caller skips the element then,
    // because the content cannot be checked without its type.
    bool
    choose_type(const xml_reader& event, frame& f, std::size_t selected) {
      const auto written = find_attribute(event, xsi_type_name);
      if (written.has_value()) {
        return choose_written_type(event, f, selected, *written);
      } else {
        report_abstract_type(event, f);
        return true;
      }
    }

    bool
    choose_written_type(const xml_reader& event, frame& f, std::size_t selected,
                        std::string_view text) {
      const auto resolved = resolve_type_name(event, text);
      if (resolved.name) {
        return choose_named_type(event, f, selected, *resolved.name);
      } else {
        report_type_problem(event, resolved.problem);
        return false;
      }
    }

    bool
    choose_named_type(const xml_reader& event, frame& f, std::size_t selected,
                      const qname& name) {
      const auto found = impl_.type_ids.find(name);
      if (found == impl_.type_ids.end()) {
        report_type_problem(event,
                            "The type " + describe(name) + " is not defined.");
        return false;
      } else if (derives_from(found->second, selected) &&
                 blocked(found->second, selected, f.element->block)) {
        report_type_problem(event, "The derivation of " + describe(name) +
                                       " is blocked.");
        return false;
      } else if (!derives_from(found->second, selected)) {
        report_type_problem(event, "The type " + describe(name) +
                                       " is not derived from the type " +
                                       describe(impl_.types[selected].name) +
                                       ".");
        return false;
      } else {
        use_type(f, found->second);
        report_abstract_type(event, f);
        return true;
      }
    }

    bool
    blocked(std::size_t type, std::size_t base,
            const derivation_controls& block) const {
      auto forbidden = impl_.types[base].block;
      forbidden.extension |= block.extension;
      forbidden.restriction |= block.restriction;
      for (std::size_t steps = 0;
           type != base && type != none && steps < impl_.types.size();
           ++steps) {
        const auto& rule = impl_.types[type];
        if (rule.by_extension ? forbidden.extension : forbidden.restriction)
          return true;
        type = rule.base;
      }
      return false;
    }

    bool
    derives_from(std::size_t type, std::size_t base) const {
      const auto& ancestors = impl_.types[type].ancestors;
      return std::binary_search(ancestors.begin(), ancestors.end(), base);
    }

    void
    report_type_problem(const xml_reader& event, std::string message) {
      report(event, attribute_path(xsi_type_name), std::move(message));
    }

    void
    report_abstract_type(const xml_reader& event, const frame& f) {
      if (f.type->is_abstract) {
        report(event, current_path(),
               "The type " + describe(f.type->name) + " is abstract.");
      }
    }

    // -- Attributes -------------------------------------------------------

    void
    check_attributes(const xml_reader& event) {
      frame& f = top();
      f.seen.assign(f.type->attributes.allowed.size(), 0);
      for (std::size_t i = 0; i < event.attribute_count(); ++i) {
        check_attribute(event, event.attribute_name(i),
                        event.attribute_value(i));
      }
      report_missing_attributes(event);
    }

    static std::size_t
    find_rule(const attribute_rules& rules, const qname& name) {
      const auto found = std::find_if(
          rules.allowed.begin(), rules.allowed.end(),
          [&](const attribute_rule& rule) { return rule.name == name; });
      return found == rules.allowed.end()
                 ? none
                 : std::size_t(found - rules.allowed.begin());
    }

    void
    check_attribute(const xml_reader& event, const qname& name,
                    std::string_view value) {
      frame& f = top();
      const attribute_rules& rules = f.type->attributes;
      const std::size_t index = find_rule(rules, name);
      if (index != none) {
        f.seen[index] = 1;
        check_attribute_value(event, name, rules.allowed[index], value);
      } else if (is_xsi(name)) {
        check_xsi(event, name, value);
      } else {
        check_other_attribute(event, name, value, rules);
      }
    }

    static const attribute_wildcard*
    matching_wildcard(const attribute_rules& rules, const qname& name) {
      const auto found = std::find_if(
          rules.wildcards.begin(), rules.wildcards.end(),
          [&](const attribute_wildcard& wc) { return wc.matches(name); });
      return found == rules.wildcards.end() ? nullptr : &*found;
    }

    // An attribute that the type does not declare: the wildcard decides.
    // A wildcard can allow the name of a prohibited attribute, because the
    // prohibition removes only the attribute use.
    void
    check_other_attribute(const xml_reader& event, const qname& name,
                          std::string_view value,
                          const attribute_rules& rules) {
      const attribute_wildcard* wildcard = matching_wildcard(rules, name);
      if (wildcard != nullptr) {
        check_wildcard_attribute(event, name, value, wildcard->process);
      } else if (std::find(rules.prohibited.begin(), rules.prohibited.end(),
                           name) != rules.prohibited.end()) {
        report(event, attribute_path(name),
               "Prohibited attribute " + describe(name) + ".");
      } else {
        report(event, attribute_path(name),
               "Undeclared attribute " + describe(name) + ".");
      }
    }

    // The wildcard allows the name.  Its processContents decides about the
    // value: skip accepts it, lax checks it when a global attribute exists,
    // and strict needs a global attribute.
    void
    check_wildcard_attribute(const xml_reader& event, const qname& name,
                             std::string_view value, process_contents process) {
      const auto global = impl_.global_attributes.find(name);
      const bool declared = global != impl_.global_attributes.end();
      if (process != process_contents::skip && declared) {
        check_attribute_value(event, name, global->second, value);
      } else if (process == process_contents::strict) {
        report(event, attribute_path(name),
               "The attribute " + describe(name) + " is not declared.");
      } else {
        // Lax without a declaration, or skip: the value is not checked.
      }
    }

    void
    check_attribute_value(const xml_reader& event, const qname& name,
                          const attribute_rule& rule, std::string_view value) {
      check_value(event, impl_.values[rule.value], value, rule.fixed,
                  rule.namespaces, "attribute", &name);
    }

    // The checks of a value in this order: the type, then the fixed value.
    // A valid value goes to the ID tables.  `attribute` is the name of the
    // attribute that holds the value, or null for the text of the open
    // element.  `what` is "attribute" or "element", for the message.
    void
    check_value(const xml_reader& event, const value_rule& type,
                std::string_view value, const std::optional<std::string>& fixed,
                const value_namespaces& ns, const char* what,
                const qname* attribute, bool supplied = false) {
      const namespace_resolver schema = std::cref(ns);
      const namespace_resolver document = [&event](std::string_view prefix) {
        return event.namespace_uri_for_prefix(prefix);
      };
      const auto& scope = supplied ? schema : document;
      const auto reason = type.checker.check_resolved(value, scope);
      const bool differs =
          !reason && fixed &&
          !type.checker.same_value_resolved(value, scope, *fixed, schema);
      if (attribute && top().dtd_rules &&
          !top().dtd_rules->accepts(event.name(), *attribute, value)) {
        report(event, value_path(attribute), "Invalid DTD attribute value.");
      } else if (!reason && !differs) {
        if (auto* node = top().node) {
          typed_text& field = attribute ? node->attributes[*attribute]
                                        : static_cast<typed_text&>(*node);
          field.text = type.checker.normalize(value);
          field.parsed = value_access::read(type.checker, value, scope);
        }
        if (observe_) observe_(type.checker, attribute, value, scope);
        register_value(event, type, value, attribute);
      } else if (reason) {
        report(event, value_path(attribute), "Invalid value: " + *reason);
      } else {
        report(event, value_path(attribute),
               std::string("The ") + what + " must have the fixed value " +
                   quoted(*fixed) + ".");
      }
    }

    void
    check_xsi(const xml_reader& event, const qname& name,
              std::string_view value) {
      if (name.local_name() == "nil") {
        check_nil_attribute(event, name, value);
      }
    }

    // XSD 1.1 3.3.4.3, clause 3: an element that is not nillable has no
    // xsi:nil at all, also with the value false.
    void
    check_nil_attribute(const xml_reader& event, const qname& name,
                        std::string_view value) {
      const auto flag = trimmed(value);
      const bool yes = flag == "true" || flag == "1";
      const bool no = flag == "false" || flag == "0";
      if (yes || no) {
        check_nillable(event, name, yes);
      } else {
        report(event, attribute_path(name),
               "The value of xsi:nil must be a boolean.");
      }
    }

    void
    check_nillable(const xml_reader& event, const qname& name, bool nil) {
      frame& f = top();
      if (f.element->nillable) {
        if (nil) set_nil(event, name);
      } else {
        report(event, attribute_path(name), "The element is not nillable.");
      }
    }

    void
    set_nil(const xml_reader& event, const qname& name) {
      frame& f = top();
      if (!f.element->fixed) {
        f.nil = true;
      } else {
        report(event, attribute_path(name),
               "An element with a fixed value cannot be nil.");
      }
    }

    void
    report_missing_attributes(const xml_reader& event) {
      frame& f = top();
      const auto& allowed = f.type->attributes.allowed;
      for (std::size_t i = 0; i < allowed.size(); ++i) {
        if (allowed[i].required && f.seen[i] == 0) {
          report(event, current_path(),
                 "Missing required attribute " + describe(allowed[i].name) +
                     ".");
        } else if (f.seen[i] == 0 &&
                   (allowed[i].default_value || allowed[i].fixed)) {
          const auto& rule = allowed[i];
          const auto& value = rule.fixed ? *rule.fixed : *rule.default_value;
          check_value(event, impl_.values[rule.value], value, rule.fixed,
                      rule.namespaces, "attribute", &rule.name, true);
        }
      }
    }

    // -- IDs --------------------------------------------------------------

    // Enters a valid value into the ID tables.  `attribute` is the name of
    // the attribute that holds the value, or null for the text of the open
    // element.
    void
    register_value(const xml_reader& event, const value_rule& type,
                   std::string_view value, const qname* attribute) {
      if (type.role == id_role::id) {
        register_id(event, type.checker.normalize(value), attribute);
      } else if (type.role == id_role::idref) {
        const std::string id = type.checker.normalize(value);
        register_references(event, std::array<std::string_view, 1>{id},
                            attribute);
      } else if (type.role == id_role::idrefs) {
        register_references(event, words(value), attribute);
      }
    }

    // The id_table decides.  The validator reports a duplicate.
    void
    register_id(const xml_reader& event, const std::string& id,
                const qname* attribute) {
      if (ids_.define(id) == id_outcome::duplicate) {
        report(event, value_path(attribute),
               "Duplicate ID " + quoted(id) + ".");
      }
    }

    // The references of one value.  A reference to an ID that exists needs
    // no entry.  A forward reference waits for the end of the document.  An
    // ID that is already pending keeps its first place, so that each missing
    // ID gives one error, and the path of the value is made at most one time
    // for the whole value (see id_table.hpp).
    template <typename Ids>
    void
    register_references(const xml_reader& event, const Ids& names,
                        const qname* attribute) {
      ids_.refer(names, event.line(), event.column(),
                 [&] { return value_path(attribute); });
    }

    // -- Text -------------------------------------------------------------

    // The text is kept when the open element needs it at its end: the value
    // of a simple type, or the text of mixed content that a fixed value
    // must equal.
    static bool
    keeps_text(const frame& f) {
      return f.type->value != none ||
             (f.element->fixed.has_value() && f.type->text_allowed);
    }

    void
    characters(const xml_reader& event) {
      if (skip_depth_ == 0 && used_ > 0) {
        frame& f = top();
        if (f.dtd_rules && f.dtd_rules->empty(f.element->name)) {
          if (!f.text_reported)
            report(event, current_path(),
                   "An EMPTY element cannot contain text.");
          f.text_reported = true;
        } else if (f.nil) {
          reject_text(event, f, "Text is not allowed in a nil element.");
        } else if (keeps_text(f)) {
          f.text.append(event.text());
        } else if (!f.type->text_allowed) {
          reject_text(event, f, "Text is not allowed here.");
        }
      }
    }

    // Reports text one time for each element.  White space is no problem.
    void
    reject_text(const xml_reader& event, frame& f, const char* message) {
      if (!f.text_reported && !only_white_space(event.text())) {
        f.text_reported = true;
        report(event, current_path(), message);
      }
    }

    // -- End of an element ------------------------------------------------

    void
    end(const xml_reader& event) {
      if (skip_depth_ > 0) {
        --skip_depth_;
      } else {
        finish(event, top());
        if (auto* node = top().node) {
          node->nil = top().nil;
          if (!node->nil) {
            for (const auto& test : top().type->assertions)
              if (!test(*node))
                report(event, current_path(), "Element assertion failed.");
            if (auto problem =
                    check_identities(*node, top().element->identities))
              report(event, current_path(), *problem);
          }
          if (node == &nodes_.front()) nodes_.clear();
        }
        pop_frame();
      }
    }

    void
    finish(const xml_reader& event, frame& f) {
      if (f.nil || f.model_failed) {
        // An element with xsi:nil has no content to check.  The content
        // model of a failed element was reported already.
      } else if (f.type->value != none) {
        check_text(event, f);
      } else {
        check_element_content(event, f);
      }
    }

    void
    check_element_content(const xml_reader& event, const frame& f) {
      if (f.type->children_allowed && !nullable(f.state)) {
        report(event, current_path(),
               "The content is incomplete. " + expected_text(*f.type, f.state));
      }
      if (f.element->fixed && f.type->text_allowed) {
        check_mixed_fixed(event, f, *f.element->fixed);
      }
    }

    // XSD 1.1 3.3.4.3, clauses 5.2.2.1 and 5.2.2.2.1: an element with mixed
    // content and a fixed value has no child elements, and its text is empty
    // or the fixed value, as a string.
    void
    check_mixed_fixed(const xml_reader& event, const frame& f,
                      const std::string& fixed) {
      if (!f.has_children && (f.text.empty() || f.text == fixed)) {
        // The element has the fixed value, or it takes the fixed value.
      } else if (f.has_children) {
        report(event, current_path(),
               "An element with a fixed value cannot have child elements.");
      } else {
        report(event, current_path(),
               "The element must have the fixed value " + quoted(fixed) + ".");
      }
    }

    void
    check_text(const xml_reader& event, const frame& f) {
      const element_rule& element = *f.element;
      const bool supplied =
          f.text.empty() && (element.fixed || element.default_value);
      if (!supplied) {
        check_value(event, impl_.values[f.type->value], f.text, element.fixed,
                    element.namespaces, "element", nullptr);
      } else {
        const auto& value =
            element.fixed ? *element.fixed : *element.default_value;
        check_value(event, impl_.values[f.type->value], value, element.fixed,
                    element.namespaces, "element", nullptr, true);
      }
    }

    grammar grammar_; // keeps the compiled data alive
    const grammar::impl& impl_;
    error_sink& errors_;
    value_observer observe_;
    std::deque<subtree> nodes_;
    std::vector<frame> frames_;
    std::size_t used_ = 0;       // the frames in use
    std::size_t skip_depth_ = 0; // inside a skipped subtree when more than 0
    path_builder path_;          // the names and positions of the open elements
    id_table ids_;
  };

  validator::validator(const grammar& g, error_sink& errors)
      : validator(g, errors, {}) {}

  validator::validator(const grammar& g, error_sink& errors,
                       value_observer observe)
      : state_(std::make_unique<state>(g, errors, std::move(observe))) {}

  bool
  validator::element_only() const {
    return state_->element_only();
  }

  validator::~validator() = default;

  void
  validator::on_event(const xml_reader& event) {
    state_->on_event(event);
  }

  void
  validator::on_end_of_document() {
    state_->on_end_of_document();
  }

  void
  validate(xml_reader& reader, const grammar& g, error_sink& errors) {
    validator checker(g, errors);
    validating_reader observed(reader, checker);
    while (observed.read()) {}
  }

} // namespace xb::validation
