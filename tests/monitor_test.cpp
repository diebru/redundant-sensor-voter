#include "rsv/monitor.hpp"

#include <gtest/gtest.h>

#include <map>

using namespace std::chrono_literals;

namespace {

rsv::Alarm alarm_of(rsv::Quantity quantity, std::uint64_t sample) {
    rsv::Alarm alarm;
    alarm.quantity = quantity;
    alarm.sample = sample;
    return alarm;
}

TEST(Monitor, RoutesAlarmsAndSilencesOnlyTheNoisyQuantity) {
    rsv::ControlRegion control;
    rsv::Mailbox<rsv::Alarm> incoming;
    std::stop_source no_more;
    for (std::uint64_t i = 1; i <= 5; ++i) {
        incoming.send(alarm_of(rsv::Quantity::altitude, i));
    }
    incoming.send(alarm_of(rsv::Quantity::temperature, 1));
    incoming.send(alarm_of(static_cast<rsv::Quantity>(9), 1));  // unknown code: ignored

    rsv::Monitor monitor({.alarm_limit = 3}, control,
                         [&] { return incoming.receive(no_more.get_token()); });
    std::map<rsv::Quantity, std::uint64_t> last_sample;
    for (int i = 0; i < 6; ++i) {
        const auto report = monitor.next_report({});
        ASSERT_TRUE(report.has_value());
        EXPECT_EQ(report->alarm.sample, last_sample[report->alarm.quantity] + 1);
        EXPECT_EQ(report->count, report->alarm.sample);
        EXPECT_EQ(report->silenced_now, report->count == 3);
        last_sample[report->alarm.quantity] = report->alarm.sample;
    }
    EXPECT_EQ(last_sample[rsv::Quantity::altitude], 5U);
    EXPECT_EQ(last_sample[rsv::Quantity::temperature], 1U);
    EXPECT_EQ(control.silenced[rsv::index_of(rsv::Quantity::altitude)].load(), 1U);
    EXPECT_EQ(control.silenced[rsv::index_of(rsv::Quantity::speed)].load(), 0U);
    EXPECT_EQ(control.silenced[rsv::index_of(rsv::Quantity::temperature)].load(), 0U);
    no_more.request_stop();
}

TEST(Monitor, BurstGetsSpacedDeadlines) {
    rsv::ControlRegion control;
    rsv::Mailbox<rsv::Alarm> incoming;
    std::stop_source no_more;
    for (std::uint64_t i = 1; i <= 3; ++i) {
        incoming.send(alarm_of(rsv::Quantity::speed, i));
    }
    rsv::Monitor monitor({.server_bandwidth = 0.5, .alarm_cost = 100ms}, control,
                         [&] { return incoming.receive(no_more.get_token()); });
    std::chrono::nanoseconds previous{0};
    for (int i = 0; i < 3; ++i) {
        const auto report = monitor.next_report({});
        ASSERT_TRUE(report.has_value());
        if (i > 0) {
            // The burst arrives at once, so each deadline is C/U = 200 ms after the previous one.
            EXPECT_EQ(report->deadline - previous, 200ms);
        }
        previous = report->deadline;
    }
    no_more.request_stop();
}

TEST(Mailbox, DrainsPendingMessagesAfterStop) {
    rsv::Mailbox<int> mailbox;
    std::stop_source stop;
    mailbox.send(1);
    stop.request_stop();
    EXPECT_EQ(mailbox.receive(stop.get_token()), 1);
    EXPECT_FALSE(mailbox.receive(stop.get_token()).has_value());
}

}  // namespace
