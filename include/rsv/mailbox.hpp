#pragma once

#include <condition_variable>
#include <mutex>
#include <optional>
#include <queue>
#include <stop_token>
#include <utility>

namespace rsv {

/// Queue between threads of the monitor (the soft real-time side, where blocking is acceptable).
template <typename T>
class Mailbox {
public:
    void send(T message) {
        {
            const std::lock_guard lock(mutex_);
            messages_.push(std::move(message));
        }
        available_.notify_one();
    }

    /// Waits for a message. After a stop request it drains the queue, then returns nothing.
    [[nodiscard]] std::optional<T> receive(const std::stop_token& stop) {
        std::unique_lock lock(mutex_);
        available_.wait(lock, stop, [this] { return !messages_.empty(); });
        if (messages_.empty()) {
            return std::nullopt;
        }
        T message = std::move(messages_.front());
        messages_.pop();
        return message;
    }

private:
    std::mutex mutex_;
    std::condition_variable_any available_;
    std::queue<T> messages_;
};

}  // namespace rsv
