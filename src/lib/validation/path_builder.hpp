#pragma once

// The path of the open element (internal header).  An error shows the path
// to the element or the attribute that it is about.
//
// The builder keeps one step for each open element: the name, and the
// position among the siblings with the same name.  It reuses its steps, so
// that the strings keep their memory between elements.
//
// Meaning.  The path of the open elements is /name for the root, and
// /name[position] for each other element.  A name is {uri}local, or local
// when it has no namespace.  A path of more than 2 * kept_steps steps shows
// the first kept_steps steps, "/...", and the last kept_steps steps, so that
// the cost of an error does not depend on the depth.
//
// Laws (test/unit/validation_validator_test.cpp checks them):
//   - current() is the path of the steps, cut as above.  An empty builder has
//     the empty path.
//   - pop() gives back the path from before the last push().
//   - child(name, position) is current() with one more step.  An empty
//     builder gives the step of the root: /name, with no position.
//   - attribute(name) is current() followed by "/@name".
//   - The cost of current(), child() and attribute() does not depend on the
//     depth.

#include "common_names.hpp"

#include <xb/qname.hpp>

#include <cstddef>
#include <string>
#include <vector>

namespace xb::validation::detail {

  class path_builder {
  public:
    /// A path shows at most this number of steps at its start and at its end.
    static constexpr std::size_t kept_steps = 8;

    /// Opens an element with the name `name`, at the position `position`
    /// among its siblings with the same name.
    void
    push(const qname& name, std::size_t position) {
      if (used_ == steps_.size()) steps_.emplace_back();
      step& next = steps_[used_++];
      next.name = name;
      next.position = position;
    }

    /// Closes the open element.
    void
    pop() {
      --used_;
    }

    /// The path of the open element.
    std::string
    current() const {
      std::string path;
      if (used_ <= 2 * kept_steps) {
        append_steps(path, 0, used_);
      } else {
        append_steps(path, 0, kept_steps);
        path += "/...";
        append_steps(path, used_ - kept_steps, used_);
      }
      return path;
    }

    /// The path of a child that is not open (yet).
    std::string
    child(const qname& name, std::size_t position) const {
      if (used_ == 0) {
        return '/' + describe(name);
      } else {
        return current() + '/' + describe(name) + '[' +
               std::to_string(position) + ']';
      }
    }

    /// The path of an attribute of the open element.
    std::string
    attribute(const qname& name) const {
      return current() + "/@" + describe(name);
    }

  private:
    struct step {
      qname name;
      std::size_t position = 1;
    };

    // The text of the step at the depth `i`.  The root has no position.
    std::string
    step_text(std::size_t i) const {
      const step& s = steps_[i];
      std::string text = '/' + describe(s.name);
      if (i > 0) text += '[' + std::to_string(s.position) + ']';
      return text;
    }

    void
    append_steps(std::string& path, std::size_t from, std::size_t to) const {
      for (std::size_t i = from; i < to; ++i) {
        path += step_text(i);
      }
    }

    std::vector<step> steps_;
    std::size_t used_ = 0;
  };

} // namespace xb::validation::detail
