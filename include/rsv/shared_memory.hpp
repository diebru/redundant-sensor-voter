#pragma once

#include <sys/mman.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <new>
#include <string>
#include <type_traits>
#include <utility>

namespace rsv {

namespace detail {
/// Maps `bytes` of a new shared memory object, replacing a stale one with the same name.
void* create_mapping(const std::string& name, std::size_t bytes);
/// Maps an existing object; returns nullptr if it does not exist yet or is still too small.
void* try_open_mapping(const std::string& name, std::size_t bytes);
void remove_mapping(const std::string& name) noexcept;
/// Calls `attempt` until it returns true; throws std::runtime_error after `timeout`.
void retry_until(const std::string& what, std::chrono::milliseconds timeout, bool (*attempt)(void*),
                 void* context);
}  // namespace detail

/// Owns the mapping of a `T` placed in POSIX shared memory. The creator also removes the name.
template <typename T>
class SharedMemory {
    static_assert(std::is_standard_layout_v<T> && std::is_trivially_destructible_v<T>);

    struct Block {
        std::atomic<std::uint64_t> ready;  // kReady once `content` has been constructed
        T content;
    };
    static constexpr std::uint64_t kReady = 0x5253'5631'0000'0000ULL + sizeof(T);  // "RSV1" + size

public:
    [[nodiscard]] static SharedMemory create(std::string name) {
        auto* block = new (detail::create_mapping(name, sizeof(Block))) Block{};
        block->ready.store(kReady, std::memory_order_release);
        return SharedMemory(std::move(name), block, true);
    }

    /// Waits until another process has created and initialised the object.
    [[nodiscard]] static SharedMemory open(std::string name, std::chrono::milliseconds timeout) {
        struct Context {
            const std::string& name;
            Block* block;
        } context{name, nullptr};
        detail::retry_until(
            "shared memory " + name, timeout,
            [](void* raw) {
                auto& c = *static_cast<Context*>(raw);
                if (c.block == nullptr) {
                    c.block = static_cast<Block*>(detail::try_open_mapping(c.name, sizeof(Block)));
                }
                return c.block != nullptr &&
                       c.block->ready.load(std::memory_order_acquire) == kReady;
            },
            &context);
        return SharedMemory(std::move(name), context.block, false);
    }

    [[nodiscard]] T& operator*() const noexcept { return block_->content; }
    [[nodiscard]] T* operator->() const noexcept { return &block_->content; }

private:
    struct Unmap {
        std::string name;
        bool owner{false};
        void operator()(Block* block) const noexcept {
            munmap(block, sizeof(Block));
            if (owner) {
                detail::remove_mapping(name);
            }
        }
    };

    SharedMemory(std::string name, Block* block, bool owner)
        : block_(block, Unmap{std::move(name), owner}) {}

    std::unique_ptr<Block, Unmap> block_;
};

}  // namespace rsv
