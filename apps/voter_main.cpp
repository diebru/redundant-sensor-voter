// Voter process: three periodic tasks, scheduled with Rate Monotonic priorities on one CPU, mask
// the faulty sensors by majority voting and publish one trusted value per quantity.

#include <array>
#include <cstdio>
#include <fstream>
#include <memory>
#include <vector>

#include "rsv/app_support.hpp"
#include "rsv/message_queue.hpp"
#include "rsv/periodic_task.hpp"
#include "rsv/rate_monotonic.hpp"
#include "rsv/shared_memory.hpp"
#include "rsv/types.hpp"
#include "rsv/voting_channel.hpp"

namespace {

using std::chrono::nanoseconds;

constexpr int kLowestFifoPriority = 50;
constexpr long kMailboxCapacity = 10;  // default limit for unprivileged users on Linux

double to_us(nanoseconds value) { return static_cast<double>(value.count()) / 1000.0; }

unsigned long long number(std::uint64_t value) { return value; }

struct Task {
    std::unique_ptr<rsv::PeriodicTask> periodic;
    std::function<const rsv::ChannelStats&()> channel_stats;
};

void print_report(const std::vector<Task>& tasks) {
    std::puts(
        "\ntask         period  prio  activations  overruns  skipped"
        "  jitter p99/max [us]  response p99/max [us]  min slack [us]");
    for (const auto& task : tasks) {
        const auto& config = task.periodic->config();
        const auto& s = task.periodic->stats();
        std::printf(
            "%-11s %4lld ms  %4d  %11llu  %8llu  %7llu  %9.0f / %7.1f  %11.0f / %7.1f  %14.1f\n",
            config.name.c_str(),
            static_cast<long long>(config.period / std::chrono::milliseconds{1}),
            config.fifo_priority, number(s.response.count()), number(s.overruns), number(s.skipped),
            to_us(s.release_jitter.quantile(0.99)), to_us(s.release_jitter.max()),
            to_us(s.response.quantile(0.99)), to_us(s.response.max()),
            s.response.count() == 0 ? 0.0 : to_us(s.min_slack));
    }
    std::puts(
        "\ntask              voted     stale    faulty  no majority     wrong"
        "  alarms sent/silenced/dropped");
    for (const auto& task : tasks) {
        const auto& c = task.channel_stats();
        std::printf("%-11s  %10llu  %8llu  %8llu  %11llu  %8llu  %llu / %llu / %llu\n",
                    task.periodic->config().name.c_str(), number(c.voted), number(c.stale),
                    number(c.faulty), number(c.no_majority), number(c.wrong), number(c.alarms_sent),
                    number(c.alarms_silenced), number(c.alarms_dropped));
    }
}

void print_schedulability(const std::vector<Task>& tasks) {
    std::vector<rsv::TaskTiming> timings;
    timings.reserve(tasks.size());
    for (const auto& task : tasks) {
        timings.push_back({task.periodic->config().period, task.periodic->stats().execution.max()});
    }
    const bool harmonic = rsv::harmonic_periods(timings);
    std::printf(
        "\nRate Monotonic check with the longest observed executions "
        "(an estimate, not a proven WCET):\n  U = %.4f, bound = %.3f (%s)\n",
        rsv::utilization(timings), harmonic ? 1.0 : rsv::liu_layland_bound(timings.size()),
        harmonic ? "harmonic periods" : "Liu & Layland");
    for (std::size_t i = 0; i < timings.size(); ++i) {
        const auto response = rsv::worst_case_response(timings, i);
        const auto name = tasks[i].periodic->config().name;
        if (response) {
            std::printf("  %-11s worst response %.1f us, deadline %.0f us\n", name.c_str(),
                        to_us(*response), to_us(timings[i].period));
        } else {
            std::printf("  %-11s may miss its deadline\n", name.c_str());
        }
    }
}

void write_csv(const std::string& path, const std::vector<Task>& tasks) {
    std::ofstream out(path);
    out << "task,period_us,priority,activations,overruns,skipped,jitter_mean_us,jitter_p99_us,"
           "jitter_max_us,response_p99_us,response_max_us,voted,stale,faulty,no_majority,wrong\n";
    for (const auto& task : tasks) {
        const auto& config = task.periodic->config();
        const auto& s = task.periodic->stats();
        const auto& c = task.channel_stats();
        out << config.name << ',' << to_us(config.period) << ',' << config.fifo_priority << ','
            << s.response.count() << ',' << s.overruns << ',' << s.skipped << ','
            << to_us(s.release_jitter.mean()) << ',' << to_us(s.release_jitter.quantile(0.99))
            << ',' << to_us(s.release_jitter.max()) << ',' << to_us(s.response.quantile(0.99))
            << ',' << to_us(s.response.max()) << ',' << c.voted << ',' << c.stale << ',' << c.faulty
            << ',' << c.no_majority << ',' << c.wrong << '\n';
    }
    if (!out) {
        throw std::runtime_error("cannot write " + path);
    }
}

int voter(int argc, char** argv) {
    const rsv::Options options(
        argc, argv, "rsv-voter: masks faulty sensors with three Rate Monotonic voting tasks.",
        {{"tick-us", "10000", "base period: temperature 1x, speed 2x, altitude 4x", false},
         {"duration", "0", "seconds to run, 0 until interrupted", false},
         {"cpu", "0", "CPU shared by the three tasks, -1 for any", false},
         {"csv", "", "also write the statistics to this file", false},
         {"rt", "", "use SCHED_FIFO (needs CAP_SYS_NICE)", true},
         {"no-temperature", "", "do not start the temperature task", true},
         {"no-speed", "", "do not start the speed task", true},
         {"no-altitude", "", "do not start the altitude task", true}});
    rsv::block_termination_signals();

    const rsv::IpcNames names(options.text("instance"));
    const auto processed = rsv::SharedMemory<rsv::ProcessedRegion>::create(names.processed);
    const auto control = rsv::SharedMemory<rsv::ControlRegion>::create(names.control);
    const auto alarms = rsv::MessageQueue<rsv::Alarm>::create(names.alarms, kMailboxCapacity);
    const auto raw = rsv::SharedMemory<rsv::RawRegion>::open(names.raw, std::chrono::seconds{5});

    const bool realtime = options.flag("rt");
    if (realtime && !rsv::lock_process_memory()) {
        std::puts("voter: memory not locked (memlock limit), page faults are possible");
    }

    const nanoseconds tick = std::chrono::microseconds{options.integer("tick-us", 100, 10'000'000)};
    const std::array periods{tick, 2 * tick, 4 * tick};
    const auto priorities = rsv::rate_monotonic_priorities(periods, kLowestFifoPriority);
    const int cpu = static_cast<int>(options.integer("cpu", -1, 1023));

    std::vector<Task> tasks;
    const auto add = [&]<std::size_t N>(rsv::Quantity quantity, std::size_t rank,
                                        const rsv::LatchedValue<rsv::Reading<N>>& input) {
        const std::string name(rsv::name_of(quantity));
        if (options.flag("no-" + name)) {
            return;
        }
        const auto send = [&alarms](const rsv::Alarm& alarm) noexcept {
            return alarms.try_send(alarm);
        };
        const auto q = rsv::index_of(quantity);
        auto channel = std::make_shared<rsv::VotingChannel<N, decltype(send)>>(
            quantity, input, processed->values[q], control->silenced[q], send);
        tasks.push_back({std::make_unique<rsv::PeriodicTask>(
                             rsv::TaskConfig{.name = name,
                                             .period = periods[rank],
                                             .fifo_priority = realtime ? priorities[rank] : 0,
                                             .cpu = cpu},
                             [channel](nanoseconds) { channel->step(rsv::monotonic_now()); }),
                         [channel]() -> const rsv::ChannelStats& { return channel->stats(); }});
    };
    add(rsv::Quantity::temperature, 0, raw->temperature);
    add(rsv::Quantity::speed, 1, raw->speed);
    add(rsv::Quantity::altitude, 2, raw->altitude);

    // Same first release for all tasks: the critical instant, the worst case for Rate Monotonic.
    const auto first_release = rsv::monotonic_now() + std::chrono::milliseconds{100};
    for (auto& task : tasks) {
        task.periodic->start(first_release);
    }
    std::printf("voter: %zu tasks running, %s\n", tasks.size(),
                realtime ? "SCHED_FIFO" : "default scheduler (no timing guarantees)");
    std::fflush(stdout);

    rsv::wait_for_termination(std::chrono::seconds{options.integer("duration", 0, 1'000'000)});
    for (auto& task : tasks) {
        task.periodic->stop();
    }

    print_report(tasks);
    print_schedulability(tasks);
    if (!options.text("csv").empty()) {
        write_csv(options.text("csv"), tasks);
    }
    for (const auto& task : tasks) {
        const auto& stats = task.channel_stats();
        if (stats.wrong != 0 || stats.voted == 0) {
            std::printf("\nvoter: FAILED, %s produced %llu wrong values out of %llu\n",
                        task.periodic->config().name.c_str(), number(stats.wrong),
                        number(stats.voted));
            return 1;
        }
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) { return rsv::run_app("rsv-voter", voter, argc, argv); }
