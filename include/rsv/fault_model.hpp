#pragma once

#include <array>
#include <cstdint>
#include <random>

#include "rsv/types.hpp"

namespace rsv {

/// Produces sensor readings affected by the failure modes of the original assignment:
///   - temperature: at most one sensor out of three reads 0;
///   - speed:       at most one sensor out of three reads a random value;
///   - altitude:    out of five sensors, at most one reads 0 and at most another one is random.
/// The remaining sensors always agree on the true value, so a strict majority always exists.
/// The sequence is fully determined by the seed.
class FaultModel {
public:
    /// `fault_probability` applies independently to each failure mode at each acquisition.
    FaultModel(double fault_probability, std::uint64_t seed);

    [[nodiscard]] std::array<std::int32_t, kTemperatureSensors> temperature(std::int32_t truth);
    [[nodiscard]] std::array<std::int32_t, kSpeedSensors> speed(std::int32_t truth);
    [[nodiscard]] std::array<std::int32_t, kAltitudeSensors> altitude(std::int32_t truth);

private:
    [[nodiscard]] bool faulty() { return fault_(engine_); }
    [[nodiscard]] std::size_t pick(std::size_t sensors);
    [[nodiscard]] std::int32_t wrong_value(std::int32_t truth);

    std::mt19937_64 engine_;
    std::bernoulli_distribution fault_;
};

/// Fault-free flight profile: slow, always positive variations around cruise values.
struct FlightState {
    std::int32_t altitude_m;
    std::int32_t speed_kmh;
    std::int32_t temperature_dk;  ///< Outside air temperature in tenths of kelvin.
};
[[nodiscard]] FlightState flight_state_at(double seconds);

}  // namespace rsv
