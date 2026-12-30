#include <gtest/gtest.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "rsv/latched_value.hpp"
#include "rsv/message_queue.hpp"
#include "rsv/shared_memory.hpp"
#include "rsv/types.hpp"

using namespace std::chrono_literals;

namespace {

std::string unique_name(const char* what) {
    return "/rsv-test-" + std::to_string(getpid()) + "-" + what;
}

struct Quad {
    std::uint64_t a, b, c, d;
};

TEST(LatchedValue, IsEmptyUntilTheFirstStore) {
    rsv::LatchedValue<Quad> value;
    EXPECT_FALSE(value.load().has_value());
    value.store({1, 2, 3, 4});
    ASSERT_TRUE(value.load().has_value());
    EXPECT_EQ(value.load()->d, 4U);
}

TEST(LatchedValue, ConcurrentReadersNeverSeeAMixedValue) {
    rsv::LatchedValue<Quad> value;
    std::atomic<bool> done{false};
    std::jthread writer([&] {
        for (std::uint64_t i = 1; i <= 300'000; ++i) {
            value.store({i, i, i, i});
        }
        done = true;
    });
    std::uint64_t last = 0;
    std::uint64_t reads = 0;
    while (!done) {
        if (const auto seen = value.load()) {
            ASSERT_TRUE(seen->a == seen->b && seen->b == seen->c && seen->c == seen->d);
            ASSERT_GE(seen->a, last) << "values must not go back in time";
            last = seen->a;
            ++reads;
        }
    }
    writer.join();
    EXPECT_GT(reads, 0U);
    EXPECT_EQ(value.load()->a, 300'000U);
}

TEST(SharedMemory, IsVisibleToAnotherProcess) {
    const auto name = unique_name("process");
    const auto region = rsv::SharedMemory<rsv::ControlRegion>::create(name);
    const pid_t child = fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
        const auto same = rsv::SharedMemory<rsv::ControlRegion>::open(name, 1s);
        same->silenced[1].store(7);
        _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    EXPECT_EQ(status, 0);
    EXPECT_EQ(region->silenced[1].load(), 7U);
}

TEST(SharedMemory, OpenTimesOutWhenNobodyCreatedIt) {
    EXPECT_THROW((void)rsv::SharedMemory<rsv::ControlRegion>::open(unique_name("missing"), 30ms),
                 std::runtime_error);
}

TEST(SharedMemory, OpenRefusesADifferentLayout) {
    const auto name = unique_name("layout");
    const auto region = rsv::SharedMemory<rsv::RawRegion>::create(name);
    EXPECT_THROW((void)rsv::SharedMemory<rsv::ControlRegion>::open(name, 30ms), std::runtime_error);
}

TEST(SharedMemory, NameDisappearsWithTheOwner) {
    const auto name = unique_name("owner");
    {
        const auto region = rsv::SharedMemory<rsv::ControlRegion>::create(name);
    }
    EXPECT_THROW((void)rsv::SharedMemory<rsv::ControlRegion>::open(name, 30ms), std::runtime_error);
}

TEST(MessageQueue, DeliversInOrderAndNeverBlocksWhenFull) {
    const auto name = unique_name("queue");
    const auto sender = rsv::MessageQueue<rsv::Alarm>::create(name, 3);
    const auto receiver = rsv::MessageQueue<rsv::Alarm>::open(name, 1s);
    for (std::uint64_t i = 1; i <= 3; ++i) {
        rsv::Alarm alarm;
        alarm.sample = i;
        EXPECT_TRUE(sender.try_send(alarm));
    }
    const auto before = std::chrono::steady_clock::now();
    EXPECT_FALSE(sender.try_send({}));
    EXPECT_LT(std::chrono::steady_clock::now() - before, 100ms);
    for (std::uint64_t i = 1; i <= 3; ++i) {
        const auto alarm = receiver.receive_for(100ms);
        ASSERT_TRUE(alarm.has_value());
        EXPECT_EQ(alarm->sample, i);
    }
    EXPECT_FALSE(receiver.receive_for(10ms).has_value());
}

TEST(MessageQueue, OpenRefusesADifferentMessageType) {
    const auto name = unique_name("type");
    const auto queue = rsv::MessageQueue<rsv::Alarm>::create(name, 2);
    EXPECT_THROW((void)rsv::MessageQueue<int>::open(name, 30ms), std::runtime_error);
}

}  // namespace
