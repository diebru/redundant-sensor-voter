#include "rsv/voting_channel.hpp"

#include <gtest/gtest.h>

#include <vector>

using namespace std::chrono_literals;

namespace {

class VotingChannelTest : public testing::Test {
protected:
    struct Recorder {
        std::vector<rsv::Alarm>* alarms;
        const bool* mailbox_full;
        bool operator()(const rsv::Alarm& alarm) const noexcept {
            if (*mailbox_full) {
                return false;
            }
            alarms->push_back(alarm);
            return true;
        }
    };

    void acquire(std::uint64_t sample, std::array<std::int32_t, 3> values, std::int32_t truth) {
        input.store({sample, 1000, values, truth});
    }

    rsv::LatchedValue<rsv::Reading<3>> input;
    rsv::LatchedValue<rsv::Processed> output;
    std::atomic<std::uint32_t> silenced{0};
    std::vector<rsv::Alarm> alarms;
    bool mailbox_full{false};
    rsv::VotingChannel<3, Recorder> channel{rsv::Quantity::speed, input, output, silenced,
                                            Recorder{&alarms, &mailbox_full}};
};

TEST_F(VotingChannelTest, PublishesTheVotedValueWithoutAlarmWhenSensorsAgree) {
    acquire(1, {840, 840, 840}, 840);
    channel.step(5ms);
    ASSERT_TRUE(output.load().has_value());
    EXPECT_EQ(output.load()->value, 840);
    EXPECT_EQ(output.load()->sample, 1U);
    EXPECT_TRUE(alarms.empty());
}

TEST_F(VotingChannelTest, DisagreementIsMaskedAndReported) {
    acquire(1, {123, 840, 840}, 840);
    channel.step(5ms);
    EXPECT_EQ(output.load()->value, 840);
    ASSERT_EQ(alarms.size(), 1U);
    EXPECT_EQ(alarms[0].quantity, rsv::Quantity::speed);
    EXPECT_EQ(alarms[0].faulty_mask, 0b001U);
    EXPECT_EQ(alarms[0].readings[0], 123);
    EXPECT_EQ(alarms[0].voted, 840);
    EXPECT_EQ(alarms[0].raised_ns, std::chrono::nanoseconds(5ms).count());
    EXPECT_EQ(channel.stats().wrong, 0U);
}

TEST_F(VotingChannelTest, OldSamplesAreNotVotedTwice) {
    channel.step(1ms);  // nothing acquired yet
    acquire(1, {123, 840, 840}, 840);
    channel.step(2ms);
    channel.step(3ms);
    EXPECT_EQ(channel.stats().voted, 1U);
    EXPECT_EQ(channel.stats().stale, 2U);
    EXPECT_EQ(alarms.size(), 1U);
}

TEST_F(VotingChannelTest, SilencedQuantityKeepsVotingButSendsNoAlarm) {
    silenced = 1;
    acquire(1, {123, 840, 840}, 840);
    channel.step(5ms);
    EXPECT_EQ(output.load()->value, 840);
    EXPECT_TRUE(alarms.empty());
    EXPECT_EQ(channel.stats().alarms_silenced, 1U);
}

TEST_F(VotingChannelTest, FullMailboxDropsTheAlarmAndCountsIt) {
    mailbox_full = true;
    acquire(1, {123, 840, 840}, 840);
    channel.step(5ms);
    EXPECT_EQ(channel.stats().alarms_dropped, 1U);
    EXPECT_EQ(channel.stats().alarms_sent, 0U);
}

TEST_F(VotingChannelTest, MissingMajorityIsFlaggedInsteadOfGuessed) {
    acquire(1, {1, 2, 3}, 840);
    channel.step(5ms);
    EXPECT_EQ(output.load()->has_majority, 0U);
    EXPECT_EQ(channel.stats().no_majority, 1U);
    ASSERT_EQ(alarms.size(), 1U);
    EXPECT_EQ(alarms[0].has_majority, 0U);
}

TEST_F(VotingChannelTest, SelfCheckNoticesFaultsBeyondTheAssumptions) {
    // Two sensors failing in the same way defeat any majority vote among three.
    acquire(1, {0, 0, 840}, 840);
    channel.step(5ms);
    EXPECT_EQ(channel.stats().wrong, 1U);
}

}  // namespace
