#include "rsv/rate_monotonic.hpp"

#include <algorithm>
#include <cmath>

namespace rsv {

using std::chrono::nanoseconds;

std::vector<int> rate_monotonic_priorities(std::span<const nanoseconds> periods,
                                           int lowest_priority) {
    std::vector<nanoseconds> levels(periods.begin(), periods.end());
    std::ranges::sort(levels, std::greater{});
    levels.erase(std::ranges::unique(levels).begin(), levels.end());

    std::vector<int> priorities;
    priorities.reserve(periods.size());
    for (const auto period : periods) {
        const auto level = std::ranges::find(levels, period) - levels.begin();
        priorities.push_back(lowest_priority + static_cast<int>(level));
    }
    return priorities;
}

double utilization(std::span<const TaskTiming> tasks) {
    double total = 0.0;
    for (const auto& task : tasks) {
        total +=
            static_cast<double>(task.execution.count()) / static_cast<double>(task.period.count());
    }
    return total;
}

double liu_layland_bound(std::size_t tasks) {
    const auto n = static_cast<double>(tasks);
    return tasks == 0 ? 1.0 : n * (std::exp2(1.0 / n) - 1.0);
}

bool harmonic_periods(std::span<const TaskTiming> tasks) {
    std::vector<nanoseconds> periods;
    for (const auto& task : tasks) {
        periods.push_back(task.period);
    }
    std::ranges::sort(periods);
    for (std::size_t i = 1; i < periods.size(); ++i) {
        if (periods[i] % periods[i - 1] != nanoseconds{0}) {
            return false;
        }
    }
    return true;
}

std::optional<nanoseconds> worst_case_response(std::span<const TaskTiming> tasks,
                                               std::size_t index) {
    const auto& task = tasks[index];
    auto response = task.execution;
    while (response <= task.period) {
        auto next = task.execution;
        for (std::size_t j = 0; j < tasks.size(); ++j) {
            const bool interferes =
                tasks[j].period < task.period || (tasks[j].period == task.period && j != index);
            if (interferes) {
                const auto activations =
                    (response + tasks[j].period - nanoseconds{1}) / tasks[j].period;
                next += activations * tasks[j].execution;
            }
        }
        if (next == response) {
            return response;
        }
        response = next;
    }
    return std::nullopt;
}

}  // namespace rsv
