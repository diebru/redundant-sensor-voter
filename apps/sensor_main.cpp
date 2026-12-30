// Sensor process: simulates the redundant sensors and writes their readings to shared memory.

#include <cstdio>

#include "rsv/app_support.hpp"
#include "rsv/fault_model.hpp"
#include "rsv/periodic_task.hpp"
#include "rsv/shared_memory.hpp"
#include "rsv/types.hpp"

namespace {

int sensor(int argc, char** argv) {
    const rsv::Options options(
        argc, argv, "rsv-sensor: simulated aircraft sensors with fault injection.",
        {{"period-us", "5000", "acquisition period in microseconds", false},
         {"fault-rate", "0.05", "probability of each failure mode per acquisition", false},
         {"seed", "1", "seed of the fault sequence", false},
         {"duration", "0", "seconds to run, 0 until interrupted", false},
         {"cpu", "-1", "CPU to run on, -1 for any", false},
         {"rt", "", "use SCHED_FIFO (needs CAP_SYS_NICE)", true},
         {"verbose", "", "print the readings about once per second", true}});
    rsv::block_termination_signals();

    const std::chrono::microseconds period{options.integer("period-us", 100, 10'000'000)};
    const bool verbose = options.flag("verbose");
    const auto print_every =
        std::max<std::uint64_t>(1, static_cast<std::uint64_t>(std::chrono::seconds{1} / period));

    const rsv::IpcNames names(options.text("instance"));
    const auto raw = rsv::SharedMemory<rsv::RawRegion>::create(names.raw);
    rsv::FaultModel faults(options.real("fault-rate", 0.0, 1.0),
                           static_cast<std::uint64_t>(options.integer("seed", 0, 1'000'000'000)));
    if (options.flag("rt") && !rsv::lock_process_memory()) {
        std::puts("sensor: memory not locked (memlock limit), page faults are possible");
    }

    const auto origin = rsv::monotonic_now() + std::chrono::milliseconds{20};
    std::uint64_t sample = 0;

    rsv::PeriodicTask task(
        {.name = "rsv-sensor",
         .period = period,
         .fifo_priority = options.flag("rt") ? 40 : 0,
         .cpu = static_cast<int>(options.integer("cpu", -1, 1023))},
        [&](std::chrono::nanoseconds release) {
            const auto state =
                rsv::flight_state_at(std::chrono::duration<double>(release - origin).count());
            ++sample;
            const auto now = rsv::monotonic_now().count();
            const auto altitude = faults.altitude(state.altitude_m);
            const auto speed = faults.speed(state.speed_kmh);
            const auto temperature = faults.temperature(state.temperature_dk);
            raw->altitude.store({sample, now, altitude, state.altitude_m});
            raw->speed.store({sample, now, speed, state.speed_kmh});
            raw->temperature.store({sample, now, temperature, state.temperature_dk});

            if (verbose && sample % print_every == 0) {
                std::printf(
                    "sensor: #%llu altitude %d %d %d %d %d | speed %d %d %d | "
                    "temperature %d %d %d\n",
                    static_cast<unsigned long long>(sample), altitude[0], altitude[1], altitude[2],
                    altitude[3], altitude[4], speed[0], speed[1], speed[2], temperature[0],
                    temperature[1], temperature[2]);
                std::fflush(stdout);
            }
        });
    task.start(origin);
    rsv::wait_for_termination(std::chrono::seconds{options.integer("duration", 0, 1'000'000)});
    task.stop();
    std::printf("sensor: %llu acquisitions, %llu overruns\n",
                static_cast<unsigned long long>(sample),
                static_cast<unsigned long long>(task.stats().overruns));
    return 0;
}

}  // namespace

int main(int argc, char** argv) { return rsv::run_app("rsv-sensor", sensor, argc, argv); }
