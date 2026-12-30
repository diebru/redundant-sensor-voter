#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>

namespace rsv {

/// Latest-value exchange between one writer and any number of readers, usable in shared memory.
///
/// The value is kept twice and a sequence number tells readers which copy is not being written
/// (the "seqcount latch" technique). Compared with a mutex or with a plain seqlock:
///   - the writer never waits for readers;
///   - a high-priority reader that preempts the writer half way through a store still finds a
///     complete copy at the first attempt, so there is no priority inversion.
/// A reader on another CPU can be overtaken by a fast writer; it retries a bounded number of times.
template <typename T>
class LatchedValue {
    static_assert(std::is_trivially_copyable_v<T>);
    static_assert(sizeof(T) % sizeof(std::uint64_t) == 0, "pad T to a multiple of 8 bytes");
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "needed across processes");

    static constexpr std::size_t kWords = sizeof(T) / sizeof(std::uint64_t);
    using Words = std::array<std::uint64_t, kWords>;
    using Slot = std::array<std::atomic<std::uint64_t>, kWords>;

public:
    static constexpr unsigned kDefaultAttempts = 8;

    /// Single writer only.
    void store(const T& value) noexcept {
        const auto words = std::bit_cast<Words>(value);
        const auto sequence = sequence_.load(std::memory_order_relaxed);
        redirect_readers(sequence + 1);  // odd: readers use slot 1
        write(slots_[0], words);
        redirect_readers(sequence + 2);  // even: readers use slot 0
        write(slots_[1], words);
    }

    /// Returns nothing if no value was ever stored or if every attempt was overtaken by the writer.
    [[nodiscard]] std::optional<T> load(unsigned attempts = kDefaultAttempts) const noexcept {
        for (; attempts > 0; --attempts) {
            const auto before = sequence_.load(std::memory_order_acquire);
            if (before < 2) {
                return std::nullopt;  // the first store is not complete yet
            }
            Words words;
            const Slot& slot = slots_[before & 1U];
            for (std::size_t i = 0; i < kWords; ++i) {
                words[i] = slot[i].load(std::memory_order_relaxed);
            }
            std::atomic_thread_fence(std::memory_order_acquire);
            if (sequence_.load(std::memory_order_relaxed) == before) {
                return std::bit_cast<T>(words);
            }
        }
        return std::nullopt;
    }

private:
    void redirect_readers(std::uint64_t sequence) noexcept {
        sequence_.store(sequence, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_release);
    }

    static void write(Slot& slot, const Words& words) noexcept {
        for (std::size_t i = 0; i < kWords; ++i) {
            slot[i].store(words[i], std::memory_order_relaxed);
        }
    }

    std::atomic<std::uint64_t> sequence_{0};
    std::array<Slot, 2> slots_{};
};

}  // namespace rsv
