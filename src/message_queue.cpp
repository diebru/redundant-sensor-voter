#include "rsv/message_queue.hpp"

#include <fcntl.h>
#include <poll.h>

#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

namespace rsv {

namespace {
constexpr auto kInvalid = static_cast<mqd_t>(-1);
}

RawMessageQueue::RawMessageQueue(std::string name, std::size_t message_bytes, long capacity)
    : name_(std::move(name)), queue_(kInvalid), owner_(true) {
    mq_unlink(name_.c_str());
    mq_attr attributes{};
    attributes.mq_maxmsg = capacity;
    attributes.mq_msgsize = static_cast<long>(message_bytes);
    queue_ = mq_open(name_.c_str(), O_CREAT | O_EXCL | O_RDWR | O_NONBLOCK | O_CLOEXEC, 0600,
                     &attributes);
    if (queue_ == kInvalid) {
        throw std::system_error(errno, std::generic_category(), "mq_open " + name_);
    }
}

RawMessageQueue::RawMessageQueue(std::string name, std::size_t message_bytes,
                                 std::chrono::milliseconds timeout)
    : name_(std::move(name)), queue_(kInvalid), owner_(false) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while ((queue_ = mq_open(name_.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC)) == kInvalid) {
        if (errno != ENOENT) {
            throw std::system_error(errno, std::generic_category(), "mq_open " + name_);
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            throw std::runtime_error("message queue " + name_ +
                                     " is not available: is the voter running?");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    mq_attr attributes{};
    if (mq_getattr(queue_, &attributes) != 0 ||
        attributes.mq_msgsize != static_cast<long>(message_bytes)) {
        mq_close(queue_);
        throw std::runtime_error("message queue " + name_ + " carries a different message type");
    }
}

RawMessageQueue::RawMessageQueue(RawMessageQueue&& other) noexcept
    : name_(std::move(other.name_)),
      queue_(std::exchange(other.queue_, kInvalid)),
      owner_(std::exchange(other.owner_, false)) {}

RawMessageQueue::~RawMessageQueue() {
    if (queue_ != kInvalid) {
        mq_close(queue_);
        if (owner_) {
            mq_unlink(name_.c_str());
        }
    }
}

bool RawMessageQueue::try_send(std::span<const std::byte> message) const noexcept {
    return mq_send(queue_, reinterpret_cast<const char*>(message.data()), message.size(), 0) == 0;
}

bool RawMessageQueue::receive_for(std::span<std::byte> message,
                                  std::chrono::milliseconds timeout) const {
    // On Linux a message queue descriptor can be polled, which allows a relative timeout that is
    // immune to changes of the system clock (mq_timedreceive uses CLOCK_REALTIME).
    pollfd waiting{.fd = queue_, .events = POLLIN, .revents = 0};
    if (poll(&waiting, 1, static_cast<int>(timeout.count())) <= 0) {
        return false;
    }
    return mq_receive(queue_, reinterpret_cast<char*>(message.data()), message.size(), nullptr) ==
           static_cast<ssize_t>(message.size());
}

}  // namespace rsv
