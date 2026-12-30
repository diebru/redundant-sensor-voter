#include "rsv/monitor.hpp"

#include <utility>

#include "rsv/periodic_task.hpp"

namespace rsv {

Monitor::Monitor(const Config& config, ControlRegion& control, Receive receive)
    : config_(config),
      control_(control),
      receive_(std::move(receive)),
      server_(config.server_bandwidth) {
    for (std::size_t q = 0; q < kQuantities; ++q) {
        workers_[q] = std::jthread([this, q](const std::stop_token& stop) { work(stop, q); });
    }
    dispatcher_ = std::jthread([this](const std::stop_token& stop) { dispatch(stop); });
}

void Monitor::stop() {
    const auto finish = [](std::jthread& thread) {
        if (thread.joinable()) {
            thread.request_stop();
            thread.join();
        }
    };
    finish(dispatcher_);
    for (auto& worker : workers_) {
        finish(worker);
    }
}

void Monitor::dispatch(const std::stop_token& stop) {
    while (!stop.stop_requested()) {
        const auto alarm = receive_();
        if (!alarm || index_of(alarm->quantity) >= kQuantities) {
            continue;
        }
        const auto deadline = server_.assign_deadline(monotonic_now(), config_.alarm_cost);
        jobs_[index_of(alarm->quantity)].send({*alarm, deadline});
    }
}

void Monitor::work(const std::stop_token& stop, std::size_t quantity) {
    std::uint64_t handled = 0;
    while (const auto job = jobs_[quantity].receive(stop)) {
        ++handled;
        const bool limit_reached = handled == config_.alarm_limit;
        if (limit_reached) {
            control_.silenced[quantity].store(1, std::memory_order_relaxed);
        }
        reports_.send({.alarm = job->alarm,
                       .count = handled,
                       .deadline = job->deadline,
                       .completed = monotonic_now(),
                       .silenced_now = limit_reached});
    }
}

}  // namespace rsv
