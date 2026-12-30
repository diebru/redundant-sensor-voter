#include "rsv/fault_model.hpp"

#include <cmath>

namespace rsv {

FaultModel::FaultModel(double fault_probability, std::uint64_t seed)
    : engine_(seed), fault_(fault_probability) {}

std::size_t FaultModel::pick(std::size_t sensors) {
    return std::uniform_int_distribution<std::size_t>{0, sensors - 1}(engine_);
}

std::int32_t FaultModel::wrong_value(std::int32_t truth) {
    std::uniform_int_distribution<std::int32_t> any{1, 20'000};
    std::int32_t value = any(engine_);
    while (value == truth) {
        value = any(engine_);
    }
    return value;
}

std::array<std::int32_t, kTemperatureSensors> FaultModel::temperature(std::int32_t truth) {
    std::array<std::int32_t, kTemperatureSensors> values{};
    values.fill(truth);
    if (faulty()) {
        values[pick(values.size())] = 0;
    }
    return values;
}

std::array<std::int32_t, kSpeedSensors> FaultModel::speed(std::int32_t truth) {
    std::array<std::int32_t, kSpeedSensors> values{};
    values.fill(truth);
    if (faulty()) {
        values[pick(values.size())] = wrong_value(truth);
    }
    return values;
}

std::array<std::int32_t, kAltitudeSensors> FaultModel::altitude(std::int32_t truth) {
    std::array<std::int32_t, kAltitudeSensors> values{};
    values.fill(truth);
    const std::size_t stuck = pick(values.size());
    if (faulty()) {
        values[stuck] = 0;
    }
    if (faulty()) {
        const std::size_t other = (stuck + 1 + pick(values.size() - 1)) % values.size();
        values[other] = wrong_value(truth);
    }
    return values;
}

FlightState flight_state_at(double seconds) {
    const auto wave = [seconds](double centre, double amplitude, double period) {
        return static_cast<std::int32_t>(
            std::lround(centre + amplitude * std::sin(2.0 * M_PI * seconds / period)));
    };
    return {.altitude_m = wave(10'500, 150, 60),
            .speed_kmh = wave(840, 25, 45),
            .temperature_dk = wave(2'230, 40, 90)};
}

}  // namespace rsv
