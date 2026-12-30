#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "rsv/latched_value.hpp"

namespace rsv {

/// Measured quantities. The numbers are the codes carried by the alarms.
enum class Quantity : std::uint32_t { altitude = 0, speed = 1, temperature = 2 };

inline constexpr std::size_t kQuantities = 3;
inline constexpr std::size_t kAltitudeSensors = 5;
inline constexpr std::size_t kSpeedSensors = 3;
inline constexpr std::size_t kTemperatureSensors = 3;
inline constexpr std::size_t kMaxSensors = 5;

[[nodiscard]] constexpr std::size_t index_of(Quantity q) noexcept {
    return static_cast<std::size_t>(q);
}

[[nodiscard]] constexpr std::string_view name_of(Quantity q) noexcept {
    constexpr std::array<std::string_view, kQuantities> names{"altitude", "speed", "temperature"};
    return names[index_of(q)];
}

/// One acquisition from a group of N redundant sensors.
template <std::size_t N>
struct Reading {
    std::uint64_t sample{0};
    std::int64_t timestamp_ns{0};
    std::array<std::int32_t, N> values{};
    /// Fault-free value. Test instrumentation only: the vote never looks at it, the voter's
    /// self-check compares it with the result after voting.
    std::int32_t truth{0};
};

/// Voted value published by the voter.
struct Processed {
    std::uint64_t sample{0};
    std::int64_t timestamp_ns{0};
    std::int32_t value{0};
    std::uint32_t faulty_mask{0};
    std::uint32_t agreeing{0};
    std::uint32_t has_majority{0};
};

/// Message sent to the monitor whenever at least one sensor of a group disagrees.
struct Alarm {
    Quantity quantity{};
    std::uint32_t faulty_mask{0};
    std::uint64_t sample{0};
    std::int64_t raised_ns{0};
    std::array<std::int32_t, kMaxSensors> readings{};
    std::uint32_t sensors{0};
    std::int32_t voted{0};
    std::uint32_t has_majority{0};
};

/// Shared memory written by the sensor process.
struct RawRegion {
    LatchedValue<Reading<kAltitudeSensors>> altitude;
    LatchedValue<Reading<kSpeedSensors>> speed;
    LatchedValue<Reading<kTemperatureSensors>> temperature;
};

/// Shared memory written by the voter process.
struct ProcessedRegion {
    std::array<LatchedValue<Processed>, kQuantities> values;
};

/// Shared memory written by the monitor: a non-zero flag silences the alarms of one quantity.
struct ControlRegion {
    std::array<std::atomic<std::uint32_t>, kQuantities> silenced{};
};

}  // namespace rsv
