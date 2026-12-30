#include "rsv/periodic_task.hpp"

#include <gtest/gtest.h>

#include <system_error>
#include <vector>

using namespace std::chrono_literals;
using std::chrono::nanoseconds;

TEST(PeriodicTask, ReleasesFollowTheNominalGrid) {
    std::vector<nanoseconds> releases;
    rsv::PeriodicTask task({.name = "grid", .period = 5ms},
                           [&](nanoseconds release) { releases.push_back(release); });
    const auto first = rsv::monotonic_now() + 5ms;
    task.start(first);
    std::this_thread::sleep_for(100ms);
    task.stop();
    ASSERT_GE(releases.size(), 5U);
    EXPECT_EQ(task.stats().response.count(), releases.size());
    for (const auto release : releases) {
        EXPECT_EQ((release - first) % 5ms, 0ns) << "delays must not shift later releases";
    }
}

TEST(PeriodicTask, OverrunIsCountedAndMissedReleasesAreSkipped) {
    int activations = 0;
    std::vector<nanoseconds> releases;
    rsv::PeriodicTask task({.name = "late", .period = 10ms}, [&](nanoseconds release) {
        releases.push_back(release);
        if (activations++ == 0) {
            std::this_thread::sleep_for(35ms);  // misses the releases at +10, +20 and +30 ms
        }
    });
    task.start(rsv::monotonic_now() + 5ms);
    std::this_thread::sleep_for(120ms);
    task.stop();
    ASSERT_GE(releases.size(), 2U);
    EXPECT_GE(task.stats().overruns, 1U);
    EXPECT_GE(task.stats().skipped, 3U);
    EXPECT_LT(task.stats().min_slack, 0ns);
    EXPECT_GE(releases[1] - releases[0], 40ms);
}

TEST(PeriodicTask, ConfigurationErrorsReachTheCaller) {
    EXPECT_THROW(rsv::PeriodicTask({.name = "zero", .period = 0ns}, [](nanoseconds) {}),
                 std::invalid_argument);
    rsv::PeriodicTask task({.name = "cpu", .period = 1ms, .cpu = 1000}, [](nanoseconds) {});
    EXPECT_THROW(task.start(rsv::monotonic_now()), std::system_error);
}

TEST(PeriodicTask, StopBeforeStartIsHarmless) {
    rsv::PeriodicTask task({.name = "idle", .period = 1ms}, [](nanoseconds) {});
    task.stop();
    EXPECT_EQ(task.stats().response.count(), 0U);
}
