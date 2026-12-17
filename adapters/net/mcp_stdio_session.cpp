#include "mcp_protocol.hpp"
#include <kairo/executor.hpp>
#include <mira/adapters/net/mcp_stdio_session.hpp>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <future>
#include <mutex>
#include <poll.h>
#include <spawn.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

namespace mira::adapters::net {
namespace {
using namespace std::chrono_literals;
using mcp::failure;
constexpr auto frame_limit = JsonLimits{}.max_document_bytes;
Error offline() { return failure(ErrorCode::Unavailable, "MCP process unavailable"); }
Error cancelled() { return failure(ErrorCode::Cancelled, "MCP process exchange cancelled"); }
Error expired() { return failure(ErrorCode::DeadlineExceeded, "MCP process deadline expired"); }

struct Pair final {
    int fd[2]{-1, -1};
    ~Pair() {
        for (int d : fd)
            if (d >= 0)
                ::close(d);
    }
};

// Only the blocking worker owns these descriptors and the child PID. A socket
// for stdin allows per-write SIGPIPE suppression without changing host signals.
struct Child final {
    int input = -1, output = -1;
    pid_t pid = -1;
    bool start(McpStdioConfig &config) {
        std::vector<char *> argv{config.executable.data()};
        for (auto &arg : config.arguments)
            argv.push_back(arg.data());
        argv.push_back(nullptr);
        char *env[] = {nullptr};
        Pair in, out;
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, in.fd) || pipe2(out.fd, O_CLOEXEC) ||
            in.fd[0] <= STDERR_FILENO || fcntl(out.fd[0], F_SETFL, O_NONBLOCK) < 0)
            return false;
        posix_spawn_file_actions_t actions;
        posix_spawnattr_t attrs;
        if (posix_spawn_file_actions_init(&actions))
            return false;
        if (posix_spawnattr_init(&attrs)) {
            posix_spawn_file_actions_destroy(&actions);
            return false;
        }
        sigset_t empty;
        sigemptyset(&empty);
        pid_t launched = -1;
        const bool ok =
            !posix_spawnattr_setpgroup(&attrs, 0) && !posix_spawnattr_setsigmask(&attrs, &empty) &&
            !posix_spawnattr_setflags(&attrs, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK) &&
            !posix_spawn_file_actions_adddup2(&actions, in.fd[1], STDIN_FILENO) &&
            !posix_spawn_file_actions_adddup2(&actions, out.fd[1], STDOUT_FILENO) &&
            !posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) &&
            !posix_spawn_file_actions_addclosefrom_np(&actions, 3) &&
            !posix_spawn(&launched, argv[0], &actions, &attrs, argv.data(), env);
        posix_spawnattr_destroy(&attrs);
        posix_spawn_file_actions_destroy(&actions);
        if (!ok)
            return false;
        pid = launched;
        input = std::exchange(in.fd[0], -1);
        output = std::exchange(out.fd[0], -1);
        return true;
    }

    bool reap() noexcept {
        if (pid < 0)
            return true;
        ::close(input);
        ::close(output);
        // Retain the leader until the last group signal so its PID cannot be reused.
        const auto start = std::chrono::steady_clock::now();
        bool term = false;
        for (;;) {
            siginfo_t info{};
            if (waitid(P_PID, static_cast<id_t>(pid), &info, WEXITED | WNOHANG | WNOWAIT) < 0) {
                if (errno == EINTR)
                    continue;
                return false;
            }
            auto elapsed = std::chrono::steady_clock::now() - start;
            if (info.si_pid || elapsed >= 300ms)
                break;
            if (!term && elapsed >= 150ms) {
                ::kill(-pid, SIGTERM);
                term = true;
            }
            ::poll(nullptr, 0, 5);
        }
        ::kill(-pid, SIGKILL);
        int status = 0;
        pid_t result;
        do {
            result = waitpid(pid, &status, 0);
        } while (result < 0 && errno == EINTR);
        return result == pid;
    }
};

struct Job final {
    std::string wire, id;
    OperationContext context;
    std::promise<Result<JsonValue>> done;
    std::size_t sent = 0;
};
} // namespace

struct McpStdioSession::State final {
    struct Worker final : kairo::IBlockingIoWorker {
        explicit Worker(const std::shared_ptr<State> &s) : state(s) {}
        std::weak_ptr<State> state;
        void wakeup() noexcept override {
            if (auto s = state.lock())
                s->notify();
        }
        void run(kairo::StopToken token) override {
            if (auto s = state.lock())
                s->run(token);
        }
    };
    explicit State(kairo::StopSource source) : stop(std::move(source)) {}
    ~State() {
        if (wake >= 0)
            ::close(wake);
    }
    kairo::StopSource stop;
    int wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    kairo::WorkerHandle worker;
    McpStdioConfig config;
    std::mutex lock;
    std::shared_ptr<Job> slot;
    bool started = false, clean = true;

    void notify() noexcept {
        while (eventfd_write(wake, 1) < 0 && errno == EINTR) {
        }
    }
    void settle(Result<JsonValue> result) {
        std::shared_ptr<Job> current;
        {
            std::lock_guard guard(lock);
            current = std::move(slot);
        }
        if (current)
            current->done.set_value(std::move(result));
    }
    void run(kairo::StopToken token) {
        Child child;
        try {
            auto error = pump(token, child);
            stop.request_stop();
            settle(std::move(error));
        } catch (...) {
            stop.request_stop();
            settle(failure(ErrorCode::Internal, "MCP process worker failed"));
            clean = child.reap();
            throw;
        }
        clean = child.reap();
    }

    Error pump(kairo::StopToken token, Child &child) {
        std::string buffer;
        while (!token.stop_requested() && !stop.stop_requested()) {
            std::shared_ptr<Job> job;
            {
                std::lock_guard guard(lock);
                job = slot;
            }
            if (job) {
                if (job->context.cancelled())
                    return cancelled();
                if (job->context.expired(Timestamp::now()))
                    return expired();
                if (child.pid < 0 && !child.start(config))
                    return offline();
            }
            const bool writing = job && job->sent < job->wire.size();
            pollfd fds[]{{wake, POLLIN, 0},
                         {child.output, POLLIN, 0},
                         {writing ? child.input : -1, POLLOUT, 0}};
            int ready = ::poll(fds, 3, job ? 10 : 100);
            if (ready < 0 && errno != EINTR)
                return offline();
            if (ready <= 0)
                continue;
            if (fds[0].revents) {
                eventfd_t n;
                while (eventfd_read(wake, &n) < 0 && errno == EINTR) {
                }
            }
            if (token.stop_requested() || stop.stop_requested())
                return cancelled();
            if (job && job->context.cancelled())
                return cancelled();
            if (job && job->context.expired(Timestamp::now()))
                return expired();
            // Consume already queued notifications before allowing another write.
            if (fds[1].revents) {
                char data[8192];
                auto n = ::read(child.output, data, sizeof(data));
                if (n < 0 && (errno == EINTR || errno == EAGAIN))
                    continue;
                if (n <= 0)
                    return offline();
                buffer.append(data, static_cast<std::size_t>(n));
                std::optional<JsonValue> reply;
                std::size_t offset = 0;
                for (;;) {
                    auto end = buffer.find('\n', offset);
                    if (end == std::string::npos)
                        break;
                    auto line = std::string_view(buffer).substr(offset, end - offset);
                    if (line.size() > frame_limit ||
                        !mcp::accept(line, job ? job->id : std::string_view{}, reply) ||
                        (reply && (!job || writing)))
                        return mcp::invalid();
                    offset = end + 1;
                }
                buffer.erase(0, offset);
                if (buffer.size() > frame_limit)
                    return mcp::invalid();
                if (reply) {
                    auto result = mcp::finish(std::move(reply));
                    if (!result && result.error().code != ErrorCode::PlatformError)
                        return result.error();
                    settle(std::move(result));
                }
                continue;
            }
            if (writing && fds[2].revents) {
                auto n = ::send(child.input, job->wire.data() + job->sent,
                                job->wire.size() - job->sent, MSG_NOSIGNAL | MSG_DONTWAIT);
                if (n < 0 && (errno == EINTR || errno == EAGAIN))
                    continue;
                if (n <= 0)
                    return offline();
                job->sent += static_cast<std::size_t>(n);
                if (job->sent == job->wire.size() && job->id.empty())
                    settle(JsonValue{JsonValue::Object{}});
            }
        }
        return cancelled();
    }
};

McpStdioSession::McpStdioSession() : state_(std::make_shared<State>(stop_)) {}
McpStdioSession::~McpStdioSession() { (void)close(make_control_context()); }
Result<std::unique_ptr<McpStdioSession>> McpStdioSession::connect(kairo::Executor &executor,
                                                                  McpStdioConfig config,
                                                                  const OperationContext &context) {
    auto nul = [](const auto &s) { return s.find('\0') != std::string::npos; };
    if (!config.executable.starts_with('/') || nul(config.executable) ||
        std::any_of(config.arguments.begin(), config.arguments.end(), nul) ||
        config.timeout <= 0ms || config.timeout > 24h)
        return failure(ErrorCode::InvalidArgument, "invalid MCP process configuration");
    if (context.cancelled())
        return cancelled();
    if (context.expired(Timestamp::now()))
        return expired();
    auto session = std::unique_ptr<McpStdioSession>(new McpStdioSession());
    auto &state = *session->state_;
    if (state.wake < 0)
        return offline();
    state.config = std::move(config);
    kairo::BlockingIoConfig io;
    io.thread_name = "mcp-stdio";
    state.worker = executor.start_worker({"mcp-stdio-" + OperationId::generate().to_string(), io,
                                          std::make_unique<State::Worker>(session->state_)});
    state.started = state.worker.started();
    if (!state.started)
        return failure(ErrorCode::ResourceExhausted, "MCP worker rejected");
    auto bounded = context;
    auto end = std::chrono::steady_clock::now() + state.config.timeout;
    bounded.deadline = std::min(end, context.deadline.value_or(end));
    auto ready = session->discover(bounded);
    if (!ready)
        return ready.error();
    if (state.stop.stop_requested())
        return offline();
    return session;
}
Result<JsonValue> McpStdioSession::exchange(std::string body, std::string id, bool,
                                            const OperationContext &context) {
    if (body.size() > frame_limit)
        return failure(ErrorCode::ResourceExhausted, "MCP request too large");
    auto job = std::make_shared<Job>();
    job->wire = std::move(body);
    job->wire.push_back('\n');
    job->id = std::move(id);
    job->context = context;
    auto end = std::chrono::steady_clock::now() + state_->config.timeout;
    job->context.deadline = std::min(end, context.deadline.value_or(end));
    auto result = job->done.get_future();
    {
        std::lock_guard guard(state_->lock);
        if (stop_.stop_requested())
            return cancelled();
        if (state_->slot)
            return failure(ErrorCode::ResourceExhausted, "MCP process busy");
        state_->slot = job;
    }
    state_->notify();
    if (result.wait_until(*job->context.deadline + 1s) != std::future_status::ready) {
        revoke();
        return expired();
    }
    return result.get();
}
Result<void> McpStdioSession::close(const OperationContext &context) {
    revoke();
    if (state_->started) {
        state_->worker.stop();
        state_->started = false;
    }
    if (!state_->clean)
        return failure(ErrorCode::Unavailable, "MCP process cleanup failed");
    if (context.cancelled())
        return cancelled();
    if (context.expired(Timestamp::now()))
        return expired();
    return {};
}
} // namespace mira::adapters::net
