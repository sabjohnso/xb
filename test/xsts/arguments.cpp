#include "arguments.hpp"

#include <map>
#include <set>

namespace xb::xsts {

  namespace {

    bool
    is_flag(const std::string& argument) {
      return argument.rfind("--", 0) == 0;
    }

  } // namespace

  std::string
  usage() {
    return "usage: xb_xsts --suite <dir> --contributor <name> "
           "--expectations <file> [--write-expectations]\n";
  }

  std::variant<driver_options, std::string>
  parse_arguments(const std::vector<std::string>& arguments) {
    const std::set<std::string> valued_flags = {"--suite", "--contributor",
                                                "--expectations"};
    std::map<std::string, std::string> values;
    bool write = false;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
      const auto& argument = arguments[i];
      const bool valued = valued_flags.count(argument) == 1;
      const bool has_value =
          i + 1 < arguments.size() && !is_flag(arguments[i + 1]);
      if (argument == "--write-expectations") {
        write = true;
      } else if (valued && has_value && values.count(argument) == 0) {
        values[argument] = arguments[++i];
      } else if (valued && has_value) {
        return argument + " is given two times";
      } else if (valued) {
        return argument + " needs a value";
      } else {
        return "unknown argument " + argument;
      }
    }
    if (values.size() == valued_flags.size()) {
      return driver_options{values["--suite"], values["--contributor"],
                            values["--expectations"], write};
    } else {
      return std::string(
          "--suite, --contributor and --expectations are necessary");
    }
  }

} // namespace xb::xsts
