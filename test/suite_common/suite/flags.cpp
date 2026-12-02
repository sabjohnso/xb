#include "suite/flags.hpp"

#include <algorithm>

namespace xb::suite {

  namespace {

    bool
    is_flag(const std::string& argument) {
      return argument.rfind("--", 0) == 0;
    }

    bool
    names(const std::vector<std::string>& flags, const std::string& argument) {
      return std::find(flags.begin(), flags.end(), argument) != flags.end();
    }

    bool
    has_value_flag(const flag_spec& spec, const std::string& argument) {
      return names(spec.necessary, argument) || names(spec.optional, argument);
    }

    // "A", "A and B", "A, B and C".
    std::string
    enumeration(const std::vector<std::string>& flags) {
      std::string text;
      for (std::size_t i = 0; i < flags.size(); ++i) {
        if (i == 0) {
          text = flags[i];
        } else if (i + 1 == flags.size()) {
          text += " and " + flags[i];
        } else {
          text += ", " + flags[i];
        }
      }
      return text;
    }

    bool
    has_all_necessary(const flag_spec& spec, const parsed_flags& parsed) {
      return std::all_of(spec.necessary.begin(), spec.necessary.end(),
                         [&](const std::string& flag) {
                           return parsed.values.count(flag) == 1;
                         });
    }

  } // namespace

  std::variant<parsed_flags, std::string>
  parse_flags(const std::vector<std::string>& arguments,
              const flag_spec& spec) {
    parsed_flags parsed;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
      const auto& argument = arguments[i];
      const bool valued = has_value_flag(spec, argument);
      const bool has_value =
          i + 1 < arguments.size() && !is_flag(arguments[i + 1]);
      if (argument == "--write-expectations") {
        parsed.write_expectations = true;
      } else if (valued && has_value && parsed.values.count(argument) == 0) {
        parsed.values[argument] = arguments[++i];
      } else if (valued && has_value) {
        return argument + " is given two times";
      } else if (valued) {
        return argument + " needs a value";
      } else {
        return "unknown argument " + argument;
      }
    }
    if (has_all_necessary(spec, parsed)) {
      return parsed;
    } else {
      return enumeration(spec.necessary) + " are necessary";
    }
  }

  std::vector<std::string>
  render_flags(const flag_spec& spec,
               const std::map<std::string, std::string>& values, bool write) {
    std::vector<std::string> arguments;
    for (const auto* flags : {&spec.necessary, &spec.optional}) {
      for (const auto& flag : *flags) {
        const auto found = values.find(flag);
        if (found != values.end()) {
          arguments.push_back(flag);
          arguments.push_back(found->second);
        }
      }
    }
    if (write) arguments.push_back("--write-expectations");
    return arguments;
  }

} // namespace xb::suite
