#include "rsv/shared_memory.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <thread>

namespace rsv::detail {

namespace {

[[noreturn]] void fail(const std::string& what) {
    throw std::system_error(errno, std::generic_category(), what);
}

class FileDescriptor {
public:
    explicit FileDescriptor(int fd) noexcept : fd_(fd) {}
    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;
    ~FileDescriptor() {
        if (fd_ >= 0) {
            close(fd_);
        }
    }
    [[nodiscard]] int get() const noexcept { return fd_; }

private:
    int fd_;
};

void* map(int fd, std::size_t bytes, const std::string& name) {
    void* address = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (address == MAP_FAILED) {
        fail("mmap " + name);
    }
    return address;
}

}  // namespace

void* create_mapping(const std::string& name, std::size_t bytes) {
    shm_unlink(name.c_str());
    const FileDescriptor fd(shm_open(name.c_str(), O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC, 0600));
    if (fd.get() < 0) {
        fail("shm_open " + name);
    }
    if (ftruncate(fd.get(), static_cast<off_t>(bytes)) != 0) {
        const int error = errno;
        shm_unlink(name.c_str());
        errno = error;
        fail("ftruncate " + name);
    }
    return map(fd.get(), bytes, name);
}

void* try_open_mapping(const std::string& name, std::size_t bytes) {
    const FileDescriptor fd(shm_open(name.c_str(), O_RDWR | O_CLOEXEC, 0));
    if (fd.get() < 0) {
        if (errno == ENOENT) {
            return nullptr;
        }
        fail("shm_open " + name);
    }
    struct stat status{};
    if (fstat(fd.get(), &status) != 0) {
        fail("fstat " + name);
    }
    if (static_cast<std::size_t>(status.st_size) < bytes) {
        return nullptr;
    }
    return map(fd.get(), bytes, name);
}

void remove_mapping(const std::string& name) noexcept { shm_unlink(name.c_str()); }

void retry_until(const std::string& what, std::chrono::milliseconds timeout, bool (*attempt)(void*),
                 void* context) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!attempt(context)) {
        if (std::chrono::steady_clock::now() >= deadline) {
            throw std::runtime_error(what + " is not available: is the other process running?");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
}

}  // namespace rsv::detail
