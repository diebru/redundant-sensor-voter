#include "rsv/majority.hpp"

#include <gtest/gtest.h>

using rsv::majority_vote;

// The vote is constexpr, so the basic properties are also checked by the compiler.
static_assert(majority_vote(std::array{20, 20, 20}).value == 20);
static_assert(majority_vote(std::array{0, 20, 20}).value == 20);
static_assert(majority_vote(std::array{0, 20, 20}).faulty_mask == 0b001);
static_assert(!majority_vote(std::array{1, 2, 3}).has_majority);

TEST(Majority, UnanimousSensorsAreAllTrusted) {
    const auto vote = majority_vote(std::array{7, 7, 7, 7, 7});
    EXPECT_TRUE(vote.has_majority);
    EXPECT_EQ(vote.value, 7);
    EXPECT_EQ(vote.agreeing, 5U);
    EXPECT_EQ(vote.faulty_mask, 0U);
}

// Regression test for the 2021 exercise. Its inner loop started from j = 0, so sensor 0 was
// compared with itself and always "won", even when it was the broken one.
TEST(Majority, FaultyFirstSensorIsOutvoted) {
    EXPECT_EQ(majority_vote(std::array{0, 20, 20}).value, 20);
    EXPECT_EQ(majority_vote(std::array{0, 777, 1000, 1000, 1000}).value, 1000);
}

TEST(Majority, EverySingleFaultPositionIsMaskedWithThreeSensors) {
    for (std::size_t faulty = 0; faulty < 3; ++faulty) {
        std::array readings{42, 42, 42};
        readings[faulty] = 0;
        const auto vote = majority_vote(readings);
        EXPECT_EQ(vote.value, 42);
        EXPECT_EQ(vote.faulty_mask, 1U << faulty);
    }
}

TEST(Majority, EveryPairOfFaultPositionsIsMaskedWithFiveSensors) {
    for (std::size_t stuck = 0; stuck < 5; ++stuck) {
        for (std::size_t random = 0; random < 5; ++random) {
            if (stuck == random) {
                continue;
            }
            std::array readings{1000, 1000, 1000, 1000, 1000};
            readings[stuck] = 0;
            readings[random] = 777;
            const auto vote = majority_vote(readings);
            EXPECT_EQ(vote.value, 1000);
            EXPECT_EQ(vote.agreeing, 3U);
            EXPECT_EQ(vote.faulty_mask, (1U << stuck) | (1U << random));
        }
    }
}

TEST(Majority, TwoAgreeingFaultsOutOfFiveDoNotWin) {
    // Accepting the first matching pair, as the 2021 code did, would return 0 here.
    EXPECT_EQ(majority_vote(std::array{0, 0, 1000, 1000, 1000}).value, 1000);
}

TEST(Majority, WithoutMajorityEverySensorIsSuspect) {
    const auto vote = majority_vote(std::array{1, 1, 2, 2, 3});
    EXPECT_FALSE(vote.has_majority);
    EXPECT_EQ(vote.agreeing, 0U);
    EXPECT_EQ(vote.faulty_mask, 0b11111U);
}
