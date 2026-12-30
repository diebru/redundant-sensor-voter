#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>

namespace rsv {

/// Outcome of a vote among redundant sensors.
template <std::integral T>
struct Vote {
    T value{};                     ///< Agreed value; meaningless without a majority.
    std::uint32_t faulty_mask{0};  ///< Bit i is set when sensor i disagrees with `value`.
    std::uint32_t agreeing{0};     ///< How many sensors reported `value`.
    bool has_majority{false};

    friend constexpr bool operator==(const Vote&, const Vote&) = default;
};

/// Strict majority vote: a value wins only when more than half of the sensors report it.
///
/// Without a majority the result is flagged and every sensor is marked as suspect: a voter must
/// never present a guess as a measurement. Constant time bound (N is fixed), no allocation.
template <std::integral T, std::size_t N>
[[nodiscard]] constexpr Vote<T> majority_vote(const std::array<T, N>& readings) noexcept {
    static_assert(N >= 3 && N % 2 == 1, "use an odd number of sensors, at least three");
    static_assert(N <= 32, "faulty_mask has 32 bits");

    // A value held by more than N/2 sensors must appear among the first N/2 + 1 of them.
    for (std::size_t candidate = 0; candidate <= N / 2; ++candidate) {
        std::uint32_t agreeing = 0;
        std::uint32_t faulty = 0;
        for (std::size_t i = 0; i < N; ++i) {
            if (readings[i] == readings[candidate]) {
                ++agreeing;
            } else {
                faulty |= std::uint32_t{1} << i;
            }
        }
        if (agreeing > N / 2) {
            return {readings[candidate], faulty, agreeing, true};
        }
    }
    constexpr auto all = static_cast<std::uint32_t>((std::uint64_t{1} << N) - 1);
    return {T{}, all, 0, false};
}

}  // namespace rsv
