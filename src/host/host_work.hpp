#pragma once

#include <kairo/executor.hpp>
#include <mira/managed_conversation.hpp>
#include <mira/sqlite_intake.hpp>

#include <condition_variable>
#include <mutex>
#include <thread>

namespace mira::host {
// A coalescing doorbell, never an authoritative queue. The writer and Kairo's
// late wakeups can retain this object without retaining the service.
struct WorkSignal final {
    std::mutex mutex;
    std::condition_variable cv;
    std::thread::id worker;
    bool ready = true; // also scan at open
    bool done = false;
    std::optional<Error> failure;
    void notify() noexcept;
};
struct WorkInput final {
    HostRoute route;
    std::string text;
    JsonValue identity;
    JsonValue refers_to;
};
bool permitted(const ServiceConfig &, const HostRoute &, HostAccess);
Result<WorkInput> unpack(const IntakeWork &);
kairo::WorkerHandle start_work(const ServiceConfig &, SqliteIntake &, std::shared_ptr<WorkSignal>);
} // namespace mira::host
