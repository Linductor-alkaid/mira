#pragma once

#include "m13_support.hpp"

#include <mira/event_store.hpp>
#include <mira/sqlite_memory_store.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <utility>

#include <kairo/executor.hpp>

namespace mira::testing {

[[nodiscard]] inline std::filesystem::path temp_dir(const std::string &tag) {
    auto base = std::filesystem::temp_directory_path();
    std::random_device device;
    auto path = base / ("mira-mnt25-" + tag + "-" + std::to_string(device()));
    std::filesystem::create_directories(path);
    return path;
}

// ---------------------------------------------------------------------------
// Owner stack: executor + MiraRuntime + FileEventStore + SqliteMemoryStore +
// WorkflowRuntime, with the documented shutdown order in close().
// ---------------------------------------------------------------------------

struct PersistenceHarness final {
    std::filesystem::path root;
    kairo::Executor executor;
    std::unique_ptr<MiraRuntime> runtime;
    std::shared_ptr<SimulatorEnvironment> environment;
    std::shared_ptr<BuiltinToolRegistry> registry;
    std::shared_ptr<FileEventStore> events;
    SessionId session{};
    std::unique_ptr<WorkflowRuntime> workflow;
    std::shared_ptr<SqliteMemoryStore> store;

    explicit PersistenceHarness(std::filesystem::path root_dir) : root(std::move(root_dir)) {
        kairo::ExecutorConfig executor_config;
        executor_config.min_threads = 4;
        executor_config.max_threads = 4;
        executor_config.queue_capacity = 64;
        if (!executor.initialize(executor_config)) {
            std::cerr << "executor initialize failed\n";
            std::abort();
        }
        runtime = std::make_unique<MiraRuntime>(RuntimeConfig{2, 16, 64});
        if (!runtime->initialize().has_value()) {
            std::cerr << "runtime initialize failed\n";
            std::abort();
        }
        environment = std::make_shared<SimulatorEnvironment>(SimulatorSetup::single_display());
        const auto opened = runtime->open_session(environment);
        if (!opened.has_value()) {
            std::cerr << "open_session failed\n";
            std::abort();
        }
        if (!opened.value().command.outcome(std::chrono::seconds(2)).has_value()) {
            std::cerr << "session open outcome failed\n";
            std::abort();
        }
        session = opened.value().id;
        registry = std::make_shared<BuiltinToolRegistry>();
        events = std::make_shared<FileEventStore>(this->root / "events");
        SqliteMemoryStoreOptions options;
        options.path = this->root / "learning.db";
        auto opened_store = SqliteMemoryStore::open(executor, options);
        if (!opened_store.has_value()) {
            std::cerr << "sqlite memory store open failed: " << opened_store.error().safe_message
                      << '\n';
            std::abort();
        }
        store = std::move(opened_store).value();
        workflow = std::make_unique<WorkflowRuntime>(executor, *runtime, session, environment,
                                                     WorkflowRuntimeConfig{});
        workflow->set_event_store(events);
        workflow->set_tool_registry(registry);
        if (!workflow->set_learning_context(store, learning_scope()).has_value()) {
            std::cerr << "set_learning_context failed\n";
            std::abort();
        }
    }

    void close() {
        if (workflow) {
            static_cast<void>(workflow->shutdown());
            workflow.reset();
        }
        if (store) {
            if (!store->close().has_value()) {
                std::cerr << "sqlite memory store close failed\n";
                std::abort();
            }
            store.reset();
        }
        if (runtime) {
            const auto shutdown = runtime->request_shutdown();
            if (shutdown.has_value()) {
                static_cast<void>(shutdown.value().outcome(std::chrono::seconds(5)));
            }
            static_cast<void>(runtime->finish_shutdown());
            runtime.reset();
        }
        if (executor.shutdown(true) != kairo::ShutdownResult::Completed) {
            std::cerr << "executor shutdown did not complete\n";
            std::abort();
        }
    }

    PersistenceHarness(const PersistenceHarness &) = delete;
    PersistenceHarness &operator=(const PersistenceHarness &) = delete;
};

} // namespace mira::testing
