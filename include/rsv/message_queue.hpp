#pragma once

#include <mqueue.h>

#include <chrono>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

namespace rsv {

/// POSIX message queue with fixed-size messages, not tied to a type.
class RawMessageQueue {
public:
    /// Creates the queue, replacing a stale one with the same name, and removes it at the end.
    RawMessageQueue(std::string name, std::size_t message_bytes, long capacity);
    /// Opens a queue created by another process, waiting for it at most `timeout`.
    RawMessageQueue(std::string name, std::size_t message_bytes, std::chrono::milliseconds timeout);

    RawMessageQueue(RawMessageQueue&& other) noexcept;
    RawMessageQueue(const RawMessageQueue&) = delete;
    RawMessageQueue& operator=(const RawMessageQueue&) = delete;
    RawMessageQueue& operator=(RawMessageQueue&&) = delete;
    ~RawMessageQueue();

    [[nodiscard]] bool try_send(std::span<const std::byte> message) const noexcept;
    [[nodiscard]] bool receive_for(std::span<std::byte> message,
                                   std::chrono::milliseconds timeout) const;

private:
    std::string name_;
    mqd_t queue_;
    bool owner_;
};

/// Mailbox carrying messages of type T between processes.
template <typename T>
class MessageQueue {
    static_assert(std::is_trivially_copyable_v<T>);

public:
    [[nodiscard]] static MessageQueue create(std::string name, long capacity) {
        return MessageQueue(RawMessageQueue(std::move(name), sizeof(T), capacity));
    }
    [[nodiscard]] static MessageQueue open(std::string name, std::chrono::milliseconds timeout) {
        return MessageQueue(RawMessageQueue(std::move(name), sizeof(T), timeout));
    }

    /// Never blocks: returns false when the queue is full. Safe to call from a real-time task.
    [[nodiscard]] bool try_send(const T& message) const noexcept {
        return queue_.try_send(std::as_bytes(std::span{&message, 1}));
    }

    [[nodiscard]] std::optional<T> receive_for(std::chrono::milliseconds timeout) const {
        T message{};
        if (!queue_.receive_for(std::as_writable_bytes(std::span{&message, 1}), timeout)) {
            return std::nullopt;
        }
        return message;
    }

private:
    explicit MessageQueue(RawMessageQueue&& queue) : queue_(std::move(queue)) {}

    RawMessageQueue queue_;
};

}  // namespace rsv
