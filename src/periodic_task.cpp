#include "rsv/periodic_task.hpp"

#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/resource.h>

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <future>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace rsv {

using std::chrono::nanoseconds;

namespace {

constexpr std::int64_t kNanosecondsPerSecond = 1'000'000'000;

void sleep_until(nanoseconds instant) noexcept {
    const timespec target{.tv_sec = instant.count() / kNanosecondsPerSecond,
                          .tv_nsec = instant.count() % kNanosecondsPerSecond};
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target, nullptr) == EINTR) {
    }
}

void check(int error, const std::string& what) {
    if (error != 0) {
        throw std::system_error(error, std::generic_category(), what);
    }
}

void configure_current_thread(const TaskConfig& config) {
    const pthread_t self = pthread_self();
    pthread_setname_np(self, config.name.substr(0, 15).c_str());
    if (config.cpu >= 0) {
        cpu_set_t cpus;
        CPU_ZERO(&cpus);
        CPU_SET(static_cast<std::size_t>(config.cpu), &cpus);
        check(pthread_setaffinity_np(self, sizeof cpus, &cpus),
              config.name + ": cannot pin to CPU " + std::to_string(config.cpu));
    }
    if (config.fifo_priority > 0) {
        const sched_param parameters{.sched_priority = config.fifo_priority};
        check(pthread_setschedparam(self, SCHED_FIFO, &parameters),
              config.name + ": cannot use SCHED_FIFO (CAP_SYS_NICE or an rtprio limit is needed)");
    }
}

}  // namespace

nanoseconds monotonic_now() noexcept {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return std::chrono::seconds{now.tv_sec} + nanoseconds{now.tv_nsec};
}

PeriodicTask::PeriodicTask(TaskConfig config, Body body)
    : config_(std::move(config)), body_(std::move(body)) {
    if (config_.period <= nanoseconds{0}) {
        throw std::invalid_argument(config_.name + ": the period must be positive");
    }
    if (config_.cpu >= CPU_SETSIZE) {
        throw std::invalid_argument(config_.name + ": CPU number out of range");
    }
}

void PeriodicTask::start(nanoseconds first_release) {
    std::promise<void> configured;
    auto outcome = configured.get_future();
    thread_ = std::jthread(
        [this, first_release, ready = std::move(configured)](const std::stop_token& stop) mutable {
            try {
                configure_current_thread(config_);
            } catch (...) {
                ready.set_exception(std::current_exception());
                return;
            }
            ready.set_value();
            run(stop, first_release);
        });
    outcome.get();  // rethrows configuration errors in the caller
}

void PeriodicTask::stop() {
    if (thread_.joinable()) {
        thread_.request_stop();
        thread_.join();
    }
}

void PeriodicTask::run(const std::stop_token& stop, nanoseconds release) {
    while (true) {
        sleep_until(release);
        if (stop.stop_requested()) {
            return;
        }
        const auto started = monotonic_now();
        body_(release);
        const auto ended = monotonic_now();

        const auto response = ended - release;
        const auto slack = config_.period - response;
        stats_.release_jitter.record(started - release);
        stats_.execution.record(ended - started);
        stats_.response.record(response);
        stats_.min_slack = std::min(stats_.min_slack, slack);

        std::int64_t elapsed_periods = 1;
        if (slack < nanoseconds{0}) {
            const auto missed = response / config_.period;  // releases already in the past
            ++stats_.overruns;
            stats_.skipped += static_cast<std::uint64_t>(missed);
            elapsed_periods += missed;
        }
        release += elapsed_periods * config_.period;
    }
}

bool lock_process_memory() {
    rlimit limit{};
    // With a finite limit MCL_FUTURE would make later allocations fail, thread stacks included.
    if (getrlimit(RLIMIT_MEMLOCK, &limit) != 0 || limit.rlim_cur != RLIM_INFINITY) {
        return false;
    }
    return mlockall(MCL_CURRENT | MCL_FUTURE) == 0;
}

}  // namespace rsv
