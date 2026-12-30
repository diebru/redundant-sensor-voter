#pragma once

#include <chrono>
#include <optional>
#include <span>
#include <vector>

namespace rsv {

struct TaskTiming {
    std::chrono::nanoseconds period;
    std::chrono::nanoseconds execution;
};

/// Rate Monotonic: the shorter the period, the higher the priority. Equal periods share a priority.
/// The longest period receives `lowest_priority`.
[[nodiscard]] std::vector<int> rate_monotonic_priorities(
    std::span<const std::chrono::nanoseconds> periods, int lowest_priority);

/// U = sum(C_i / T_i).
[[nodiscard]] double utilization(std::span<const TaskTiming> tasks);

/// Liu & Layland: n periodic tasks are schedulable under RM if U <= n (2^(1/n) - 1).
[[nodiscard]] double liu_layland_bound(std::size_t tasks);

/// True when every period divides all the longer ones. RM is then feasible up to U = 1.
[[nodiscard]] bool harmonic_periods(std::span<const TaskTiming> tasks);

/// Exact worst-case response time of `tasks[index]` with deadlines equal to periods and
/// independent tasks: R = C_i + sum over shorter periods of ceil(R / T_j) C_j.
/// Returns nothing when the deadline can be missed.
[[nodiscard]] std::optional<std::chrono::nanoseconds> worst_case_response(
    std::span<const TaskTiming> tasks, std::size_t index);

}  // namespace rsv
