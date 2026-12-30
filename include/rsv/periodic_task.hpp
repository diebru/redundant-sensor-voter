#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

#include "rsv/latency_histogram.hpp"

namespace rsv {

/// CLOCK_MONOTONIC as a duration since its epoch.
[[nodiscard]] std::chrono::nanoseconds monotonic_now() noexcept;

struct TaskConfig {
    std::string name;
    std::chrono::nanoseconds period{};
    int fifo_priority{0};  ///< 1..99 selects SCHED_FIFO, 0 keeps the default scheduler.
    int cpu{-1};           ///< CPU the task is pinned to, -1 for no pinning.
};

struct TaskStats {
    LatencyHistogram release_jitter;  ///< Wake-up time minus nominal release time.
    LatencyHistogram execution;       ///< Duration of the body, preemptions included.
    LatencyHistogram response;        ///< End of the body minus nominal release time.
    std::chrono::nanoseconds min_slack{std::chrono::nanoseconds::max()};
    std::uint64_t overruns{0};  ///< Activations that ended after their deadline (= next release).
    std::uint64_t skipped{0};   ///< Releases dropped because a previous activation was late.
};

/// Periodic task released at absolute times, so that delays never accumulate.
///
/// Deadlines equal periods. After an overrun the releases that already passed are skipped instead
/// of being executed in a burst: with sensor data only the most recent sample matters.
class PeriodicTask {
public:
    using Body = std::function<void(std::chrono::nanoseconds release)>;

    PeriodicTask(TaskConfig config, Body body);

    /// Starts the task; the first release is at `first_release`.
    /// Throws std::system_error if the requested priority or CPU cannot be set.
    void start(std::chrono::nanoseconds first_release);

    /// Asks the task to stop after the current activation and waits for it.
    void stop();

    [[nodiscard]] const TaskConfig& config() const noexcept { return config_; }

    /// Valid only before start() or after stop().
    [[nodiscard]] const TaskStats& stats() const noexcept { return stats_; }

private:
    void run(const std::stop_token& stop, std::chrono::nanoseconds release);

    TaskConfig config_;
    Body body_;
    TaskStats stats_;
    std::jthread thread_;  // last member: joined before the others are destroyed
};

/// Locks the process memory in RAM to avoid page faults in real-time code.
/// Returns false, changing nothing, when the memlock limit is not unlimited.
bool lock_process_memory();

}  // namespace rsv
