#include <gtest/gtest.h>

#include <vector>

#include "rsv/latency_histogram.hpp"
#include "rsv/rate_monotonic.hpp"
#include "rsv/total_bandwidth_server.hpp"

using namespace std::chrono_literals;
using rsv::TaskTiming;
using std::chrono::nanoseconds;

TEST(RateMonotonic, ShorterPeriodsGetHigherPriorities) {
    const std::vector<nanoseconds> periods{40ms, 10ms, 20ms, 10ms};
    EXPECT_EQ(rsv::rate_monotonic_priorities(periods, 50), (std::vector<int>{50, 52, 51, 52}));
}

TEST(RateMonotonic, LiuLaylandBoundMatchesTheKnownValues) {
    EXPECT_DOUBLE_EQ(rsv::liu_layland_bound(1), 1.0);
    EXPECT_NEAR(rsv::liu_layland_bound(2), 0.828, 0.001);
    EXPECT_NEAR(rsv::liu_layland_bound(3), 0.780, 0.001);
}

TEST(RateMonotonic, HarmonicPeriodsAreSchedulableUpToFullUtilization) {
    const std::vector<TaskTiming> tasks{{10ms, 5ms}, {20ms, 5ms}, {40ms, 10ms}};
    EXPECT_DOUBLE_EQ(rsv::utilization(tasks), 1.0);
    EXPECT_TRUE(rsv::harmonic_periods(tasks));
    EXPECT_EQ(rsv::worst_case_response(tasks, 2), 40ms);
}

TEST(RateMonotonic, ResponseTimeIncludesPreemptions) {
    // R3 = 5 + ceil(R3/7)*3 + ceil(R3/12)*3 converges to 20.
    const std::vector<TaskTiming> tasks{{7ms, 3ms}, {12ms, 3ms}, {20ms, 5ms}};
    EXPECT_FALSE(rsv::harmonic_periods(tasks));
    EXPECT_EQ(rsv::worst_case_response(tasks, 0), 3ms);
    EXPECT_EQ(rsv::worst_case_response(tasks, 1), 6ms);
    EXPECT_EQ(rsv::worst_case_response(tasks, 2), 20ms);
}

TEST(RateMonotonic, OverloadIsDetected) {
    const std::vector<TaskTiming> tasks{{10ms, 6ms}, {15ms, 8ms}};
    EXPECT_FALSE(rsv::worst_case_response(tasks, 1).has_value());
}

TEST(TotalBandwidthServer, ReproducesTheTextbookSchedule) {
    // Us = 1/4; requests (arrival, cost) = (3,1), (9,2), (14,1) get deadlines 7, 17, 21.
    rsv::TotalBandwidthServer server(0.25);
    EXPECT_EQ(server.assign_deadline(3ms, 1ms), 7ms);
    EXPECT_EQ(server.assign_deadline(9ms, 2ms), 17ms);
    EXPECT_EQ(server.assign_deadline(14ms, 1ms), 21ms);
}

TEST(TotalBandwidthServer, RejectsImpossibleBandwidth) {
    EXPECT_THROW(rsv::TotalBandwidthServer{0.0}, std::invalid_argument);
    EXPECT_THROW(rsv::TotalBandwidthServer{1.5}, std::invalid_argument);
}

TEST(LatencyHistogram, ReportsMeanMaximumAndQuantiles) {
    rsv::LatencyHistogram histogram;
    EXPECT_EQ(histogram.quantile(0.99), 0ns);
    for (int i = 0; i < 99; ++i) {
        histogram.record(5us);
    }
    histogram.record(25ms);  // beyond the last bucket
    EXPECT_EQ(histogram.count(), 100U);
    EXPECT_EQ(histogram.max(), 25ms);
    EXPECT_EQ(histogram.quantile(0.99), 6us);  // upper edge of the [5, 6) us bucket
    EXPECT_EQ(histogram.quantile(1.0), 25ms);
    EXPECT_EQ(histogram.mean(), 254'950ns);
}
