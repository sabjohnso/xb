#pragma once
/// @file
/// A processor for the unit tests of the runner and the driver.  The first
/// word of the schema file text gives the verdict of the load: "ok" loads,
/// and each other text does not load.  A document is valid when its text
/// contains "good".  The processor records the paths of each load and the
/// text of each schema file.

#include "processor.hpp"
#include "suite/file_io.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace xb::relaxng_suite::testing {

  class fake_processor final : public processor {
  public:
    load_outcome
    load(const std::filesystem::path& schema_file,
         const resource_map& files) const override {
      resources = files;
      loads.push_back(schema_file);
      const auto text = suite::read_file(schema_file);
      load_outcome out;
      if (text.find("ok") != std::string::npos) {
        out.outcome = {verdict::valid, ""};
        out.schema = std::make_unique<schema>();
      } else {
        out.outcome = {verdict::invalid, "schema detail"};
      }
      return out;
    }

    mutable resource_map resources;
    mutable std::vector<std::filesystem::path> loads;

  private:
    class schema final : public loaded_schema {
    public:
      check_outcome
      check(const std::string& document) const override {
        return document.find("good") != std::string::npos
                   ? check_outcome{verdict::valid, ""}
                   : check_outcome{verdict::invalid, "instance detail"};
      }
    };
  };

} // namespace xb::relaxng_suite::testing
