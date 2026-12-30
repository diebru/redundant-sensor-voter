#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace rsv {

/// Fixed-size latency histogram with 1 us buckets. Recording takes constant time and never
/// allocates, so it can run inside a real-time task. Not thread-safe: read it after the task ended.
class LatencyHistogram {
public:
    using Nanoseconds = std::chrono::nanoseconds;
    static constexpr std::size_t kBuckets = 10'000;  // the last bucket also collects >= 10 ms

    void record(Nanoseconds value) noexcept {
        value = std::max(value, Nanoseconds{0});
        const auto us = static_cast<std::size_t>(value.count() / 1000);
        ++buckets_[std::min(us, kBuckets - 1)];
        ++count_;
        total_ += value;
        max_ = std::max(max_, value);
    }

    [[nodiscard]] std::uint64_t count() const noexcept { return count_; }
    [[nodiscard]] Nanoseconds max() const noexcept { return max_; }
    [[nodiscard]] Nanoseconds mean() const noexcept {
        return count_ == 0 ? Nanoseconds{0} : total_ / static_cast<std::int64_t>(count_);
    }

    /// Upper edge of the bucket holding the given quantile (0 < q <= 1), never above max().
    [[nodiscard]] Nanoseconds quantile(double q) const noexcept {
        if (count_ == 0) {
            return Nanoseconds{0};
        }
        const auto target = std::max<std::uint64_t>(
            1, static_cast<std::uint64_t>(q * static_cast<double>(count_) + 0.999999));
        std::uint64_t seen = 0;
        for (std::size_t i = 0; i + 1 < kBuckets; ++i) {
            seen += buckets_[i];
            if (seen >= target) {
                return std::min(Nanoseconds{static_cast<std::int64_t>(i + 1) * 1000}, max_);
            }
        }
        return max_;
    }

private:
    std::array<std::uint32_t, kBuckets> buckets_{};
    std::uint64_t count_{0};
    Nanoseconds total_{0};
    Nanoseconds max_{0};
};

}  // namespace rsv
