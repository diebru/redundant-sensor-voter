#include <gtest/gtest.h>

#include <algorithm>

#include "rsv/fault_model.hpp"
#include "rsv/majority.hpp"

namespace {

constexpr int kSamples = 200'000;

template <typename Values>
long disagreeing(const Values& values, std::int32_t truth) {
    return std::ranges::count_if(values, [&](auto v) { return v != truth; });
}

// Property: under the assumed failure modes the voted value is always the true one, and the faulty
// mask names exactly the sensors that disagree.
template <typename Acquire>
int count_masked(Acquire acquire, long max_faults) {
    int faulty_samples = 0;
    for (int i = 0; i < kSamples; ++i) {
        const std::int32_t truth = 1 + i % 15'000;
        const auto readings = acquire(truth);
        const auto vote = rsv::majority_vote(readings);
        const auto faults = disagreeing(readings, truth);
        EXPECT_LE(faults, max_faults);
        EXPECT_TRUE(vote.has_majority);
        EXPECT_EQ(vote.value, truth);
        EXPECT_EQ(std::popcount(vote.faulty_mask), faults);
        faulty_samples += faults > 0 ? 1 : 0;
        if (testing::Test::HasFailure()) {
            break;
        }
    }
    return faulty_samples;
}

TEST(FaultMasking, TemperatureIsAlwaysCorrect) {
    rsv::FaultModel model(0.5, 11);
    EXPECT_GT(count_masked([&](auto truth) { return model.temperature(truth); }, 1), kSamples / 3);
}

TEST(FaultMasking, SpeedIsAlwaysCorrect) {
    rsv::FaultModel model(0.5, 12);
    EXPECT_GT(count_masked([&](auto truth) { return model.speed(truth); }, 1), kSamples / 3);
}

TEST(FaultMasking, AltitudeIsAlwaysCorrectWithTwoFaults) {
    rsv::FaultModel model(0.5, 13);
    EXPECT_GT(count_masked([&](auto truth) { return model.altitude(truth); }, 2), kSamples / 2);
}

TEST(FaultModel, NeverFailsWithZeroProbability) {
    rsv::FaultModel model(0.0, 1);
    for (int i = 0; i < 1000; ++i) {
        EXPECT_EQ(disagreeing(model.altitude(100), 100), 0);
    }
}

TEST(FaultModel, SameSeedGivesSameSequence) {
    rsv::FaultModel a(0.3, 99);
    rsv::FaultModel b(0.3, 99);
    for (int i = 0; i < 1000; ++i) {
        EXPECT_EQ(a.altitude(500), b.altitude(500));
        EXPECT_EQ(a.speed(500), b.speed(500));
    }
}

TEST(FlightProfile, ValuesStayPositiveSoThatZeroIsAlwaysAFault) {
    for (int second = 0; second < 600; ++second) {
        const auto state = rsv::flight_state_at(second);
        EXPECT_GT(state.altitude_m, 0);
        EXPECT_GT(state.speed_kmh, 0);
        EXPECT_GT(state.temperature_dk, 0);
    }
}

}  // namespace
