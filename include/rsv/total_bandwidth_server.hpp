#pragma once

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace rsv {

/// Total Bandwidth Server (Spuri & Buttazzo): gives every aperiodic request a deadline so that
/// aperiodic work never uses more than a fraction `bandwidth` of the CPU:
///
///     d_k = max(r_k, d_{k-1}) + C_k / U_s
class TotalBandwidthServer {
public:
    using Nanoseconds = std::chrono::nanoseconds;

    explicit TotalBandwidthServer(double bandwidth) : bandwidth_(bandwidth) {
        if (!(bandwidth > 0.0 && bandwidth <= 1.0)) {
            throw std::invalid_argument("server bandwidth must be in (0, 1]");
        }
    }

    /// `arrival` is r_k and `cost` is C_k, the estimated computation time of the request.
    [[nodiscard]] Nanoseconds assign_deadline(Nanoseconds arrival, Nanoseconds cost) noexcept {
        const auto budget = std::chrono::duration<double, std::nano>(cost) / bandwidth_;
        previous_ = std::max(arrival, previous_) + std::chrono::duration_cast<Nanoseconds>(budget);
        return previous_;
    }

private:
    double bandwidth_;
    Nanoseconds previous_{0};
};

}  // namespace rsv
