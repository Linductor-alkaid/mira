#pragma once

#include <kairo/executor.hpp>

#include <cstddef>
#include <stdexcept>

namespace mira::testing {

// For standalone runtime tests without a host fixture. Declare before the runtime.
struct RuntimeExecutor final {
    kairo::Executor executor;

    explicit RuntimeExecutor(std::size_t threads = 2, std::size_t queue = 64,
                             std::size_t in_flight = 1024) {
        kairo::ExecutorConfig config;
        config.min_threads = config.max_threads = threads;
        config.queue_capacity = queue;
        config.task_graph_retention_capacity = config.max_in_flight_tasks = in_flight;
        if (!executor.initialize(config))
            throw std::runtime_error("test Executor initialization failed");
    }
    ~RuntimeExecutor() { (void)executor.shutdown(true); }
};

} // namespace mira::testing
