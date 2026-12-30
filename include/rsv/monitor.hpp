#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <thread>

#include "rsv/mailbox.hpp"
#include "rsv/total_bandwidth_server.hpp"
#include "rsv/types.hpp"

namespace rsv {

/// Alarm handled by the monitor, with the timing assigned by the bandwidth server.
struct Report {
    Alarm alarm;
    std::uint64_t count{0};  ///< Alarms of this quantity handled so far.
    std::chrono::nanoseconds deadline{};
    std::chrono::nanoseconds completed{};
    bool silenced_now{false};  ///< This alarm reached the limit and silenced the quantity.
};

/// Alarm pipeline of the monitor process:
///
///   receive() -> dispatcher thread (TBS) -> one worker per quantity -> report()
///
/// The dispatcher gives each alarm a deadline and wakes the worker matching its code. The worker
/// silences its quantity after `alarm_limit` alarms, so that a broken sensor cannot flood the crew.
class Monitor {
public:
    using Receive = std::function<std::optional<Alarm>()>;  ///< May block for a short time.

    struct Config {
        std::uint64_t alarm_limit{20};
        double server_bandwidth{0.25};
        std::chrono::nanoseconds alarm_cost{std::chrono::microseconds{200}};
    };

    Monitor(const Config& config, ControlRegion& control, Receive receive);
    ~Monitor() { stop(); }
    Monitor(const Monitor&) = delete;
    Monitor& operator=(const Monitor&) = delete;

    /// Stops the threads in pipeline order, so that every received alarm is still reported.
    void stop();

    /// Next handled alarm, for the thread that prints them.
    [[nodiscard]] std::optional<Report> next_report(const std::stop_token& stop) {
        return reports_.receive(stop);
    }

private:
    struct Job {
        Alarm alarm;
        std::chrono::nanoseconds deadline;
    };

    void dispatch(const std::stop_token& stop);
    void work(const std::stop_token& stop, std::size_t quantity);

    Config config_;
    ControlRegion& control_;
    Receive receive_;
    TotalBandwidthServer server_;
    std::array<Mailbox<Job>, kQuantities> jobs_;
    Mailbox<Report> reports_;
    std::array<std::jthread, kQuantities> workers_;
    std::jthread dispatcher_;
};

}  // namespace rsv
