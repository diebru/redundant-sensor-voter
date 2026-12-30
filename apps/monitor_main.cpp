// Monitor process: receives the alarms of the voter, prints them and silences noisy quantities.

#include <cstdio>
#include <string>

#include "rsv/app_support.hpp"
#include "rsv/message_queue.hpp"
#include "rsv/monitor.hpp"
#include "rsv/shared_memory.hpp"
#include "rsv/types.hpp"

namespace {

std::string describe(const rsv::Report& report) {
    const auto& alarm = report.alarm;
    std::string faulty;
    std::string readings;
    for (std::uint32_t i = 0; i < alarm.sensors && i < rsv::kMaxSensors; ++i) {
        readings += (i == 0 ? "" : " ") + std::to_string(alarm.readings[i]);
        if ((alarm.faulty_mask >> i & 1U) != 0) {
            faulty += (faulty.empty() ? "" : ",") + std::to_string(i);
        }
    }
    const std::string voted = alarm.has_majority != 0 ? std::to_string(alarm.voted) : "NO MAJORITY";
    return "sample " + std::to_string(alarm.sample) + ", readings [" + readings + "], voted " +
           voted + ", faulty sensor " + faulty;
}

int monitor(int argc, char** argv) {
    const rsv::Options options(
        argc, argv, "rsv-monitor: prints the sensor alarms raised by the voter.",
        {{"alarm-limit", "20", "alarms after which a quantity is silenced", false},
         {"bandwidth", "0.25", "CPU fraction of the Total Bandwidth Server", false},
         {"duration", "0", "seconds to run, 0 until interrupted", false}});
    rsv::block_termination_signals();

    const rsv::IpcNames names(options.text("instance"));
    const auto timeout = std::chrono::seconds{5};
    const auto control = rsv::SharedMemory<rsv::ControlRegion>::open(names.control, timeout);
    const auto alarms = rsv::MessageQueue<rsv::Alarm>::open(names.alarms, timeout);

    rsv::Monitor pipeline(
        {.alarm_limit = static_cast<std::uint64_t>(options.integer("alarm-limit", 1, 1'000'000)),
         .server_bandwidth = options.real("bandwidth", 0.01, 1.0)},
        *control, [&alarms] { return alarms.receive_for(std::chrono::milliseconds{50}); });

    unsigned long long handled = 0;
    unsigned long long late = 0;
    std::jthread printer([&](const std::stop_token& stop) {
        while (const auto report = pipeline.next_report(stop)) {
            const std::string name(rsv::name_of(report->alarm.quantity));
            ++handled;
            late += report->completed > report->deadline ? 1 : 0;
            std::printf("monitor: %-11s alarm %llu: %s\n", name.c_str(),
                        static_cast<unsigned long long>(report->count), describe(*report).c_str());
            if (report->silenced_now) {
                std::printf("monitor: %s silenced after %llu alarms\n", name.c_str(),
                            static_cast<unsigned long long>(report->count));
            }
            std::fflush(stdout);
        }
    });

    rsv::wait_for_termination(std::chrono::seconds{options.integer("duration", 0, 1'000'000)});
    pipeline.stop();
    printer.request_stop();
    printer.join();
    std::printf("monitor: %llu alarms handled, %llu after the deadline set by the server\n",
                handled, late);
    return 0;
}

}  // namespace

int main(int argc, char** argv) { return rsv::run_app("rsv-monitor", monitor, argc, argv); }
