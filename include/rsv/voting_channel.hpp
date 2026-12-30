#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>

#include "rsv/majority.hpp"
#include "rsv/types.hpp"

namespace rsv {

struct ChannelStats {
    std::uint64_t voted{0};        ///< New samples voted and published.
    std::uint64_t stale{0};        ///< Activations without a new sample from the sensors.
    std::uint64_t faulty{0};       ///< Samples in which at least one sensor disagreed.
    std::uint64_t no_majority{0};  ///< Samples without a strict majority.
    std::uint64_t alarms_sent{0};
    std::uint64_t alarms_silenced{0};  ///< Not sent because the monitor asked to stop.
    std::uint64_t alarms_dropped{0};   ///< Not sent because the mailbox was full.
    std::uint64_t wrong{0};  ///< Voted value different from the injected truth. Must stay 0.
};

/// Body of one voter task: read the latest sample of N sensors, vote, publish, raise an alarm.
///
/// `SendAlarm` is a callable `bool(const Alarm&) noexcept` that must not block; injecting it keeps
/// the logic testable without a message queue. No step allocates, locks or performs file I/O.
template <std::size_t N, typename SendAlarm>
class VotingChannel {
public:
    VotingChannel(Quantity quantity, const LatchedValue<Reading<N>>& input,
                  LatchedValue<Processed>& output, const std::atomic<std::uint32_t>& silenced,
                  SendAlarm send_alarm)
        : quantity_(quantity),
          input_(input),
          output_(output),
          silenced_(silenced),
          send_alarm_(std::move(send_alarm)) {}

    void step(std::chrono::nanoseconds now) noexcept {
        const auto reading = input_.load();
        if (!reading || reading->sample == last_sample_) {
            ++stats_.stale;
            return;
        }
        last_sample_ = reading->sample;

        const auto vote = majority_vote(reading->values);
        output_.store({.sample = reading->sample,
                       .timestamp_ns = reading->timestamp_ns,
                       .value = vote.value,
                       .faulty_mask = vote.faulty_mask,
                       .agreeing = vote.agreeing,
                       .has_majority = vote.has_majority ? 1U : 0U});
        ++stats_.voted;

        if (!vote.has_majority) {
            ++stats_.no_majority;
        } else if (vote.value != reading->truth) {
            ++stats_.wrong;
        }
        if (vote.faulty_mask != 0) {
            ++stats_.faulty;
            raise(*reading, vote, now);
        }
    }

    [[nodiscard]] const ChannelStats& stats() const noexcept { return stats_; }

private:
    void raise(const Reading<N>& reading, const Vote<std::int32_t>& vote,
               std::chrono::nanoseconds now) noexcept {
        if (silenced_.load(std::memory_order_relaxed) != 0) {
            ++stats_.alarms_silenced;
            return;
        }
        Alarm alarm{.quantity = quantity_,
                    .faulty_mask = vote.faulty_mask,
                    .sample = reading.sample,
                    .raised_ns = now.count(),
                    .readings = {},
                    .sensors = static_cast<std::uint32_t>(N),
                    .voted = vote.value,
                    .has_majority = vote.has_majority ? 1U : 0U};
        std::ranges::copy(reading.values, alarm.readings.begin());
        ++(send_alarm_(alarm) ? stats_.alarms_sent : stats_.alarms_dropped);
    }

    Quantity quantity_;
    const LatchedValue<Reading<N>>& input_;
    LatchedValue<Processed>& output_;
    const std::atomic<std::uint32_t>& silenced_;
    SendAlarm send_alarm_;
    std::uint64_t last_sample_{0};  // the sensor process numbers samples from 1
    ChannelStats stats_;
};

}  // namespace rsv
