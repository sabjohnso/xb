#pragma once
/// @file
/// A processor for the unit tests of the runner and the driver.  A table
/// gives the verdict of each file.  The processor records the documents of
/// each load.  It obeys the contract of processor.hpp.

#include "processor.hpp"

#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace xb::xsts::testing {

  class fake_processor final : public processor {
  public:
    explicit fake_processor(
        std::map<std::filesystem::path, verdict> verdicts = {})
        : verdicts_(std::move(verdicts)) {}

    /// The verdict of the schema is the verdict of its first document, or
    /// not_checked for a load without documents.
    load_outcome
    load(const std::vector<std::filesystem::path>& documents) const override {
      {
        // The runner can call load from several threads.
        const std::lock_guard<std::mutex> lock(loads_mutex_);
        loads.push_back(documents);
      }
      const auto v =
          documents.empty() ? verdict::not_checked : verdict_of(documents[0]);
      load_outcome out;
      out.outcome = {v, v == verdict::valid ? "" : "schema detail"};
      if (v == verdict::valid) out.schema = std::make_unique<schema>(*this);
      return out;
    }

    /// The documents of each call of load, in order.
    mutable std::vector<std::vector<std::filesystem::path>> loads;

  private:
    class schema final : public loaded_schema {
    public:
      explicit schema(const fake_processor& owner) : owner_(owner) {}

      check_outcome
      check(const std::filesystem::path& instance) const override {
        const auto v = owner_.verdict_of(instance);
        return {v, v == verdict::valid ? "" : "instance detail"};
      }

    private:
      const fake_processor& owner_;
    };

    verdict
    verdict_of(const std::filesystem::path& file) const {
      const auto it = verdicts_.find(file);
      return it == verdicts_.end() ? verdict::not_checked : it->second;
    }

    std::map<std::filesystem::path, verdict> verdicts_;
    mutable std::mutex loads_mutex_;
  };

} // namespace xb::xsts::testing
