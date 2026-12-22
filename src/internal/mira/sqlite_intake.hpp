#pragma once

#include <mira/core_contracts.hpp>

#include <filesystem>
#include <future>
#include <memory>

namespace kairo {
class Executor;
}

namespace mira {
// One serial owner of durable intake. A missing original means lookup only.
class SqliteIntake final {
  public:
    static Result<std::unique_ptr<SqliteIntake>> open(kairo::Executor &,
                                                      const std::filesystem::path &, Id128 agent,
                                                      std::uint64_t bytes, std::size_t capacity);
    ~SqliteIntake();
    Result<std::future<Result<Id128>>> submit(std::string identity, std::string destination,
                                              std::optional<std::string> original);
    // On success the result counts durable inputs still awaiting classification.
    Result<std::size_t> close_until(std::chrono::steady_clock::time_point);

  private:
    class Impl;
    explicit SqliteIntake(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};
} // namespace mira
