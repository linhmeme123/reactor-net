#include "completion_queue.hpp"
#include <algorithm>

#include <sys/eventfd.h>
#include <unistd.h>

#include <cerrno>
#include <utility>
#include <exception>
#include <system_error>

CompletionQueue::CompletionQueue(bool metrics) : metrics_(metrics)
{
    notify_fd_ = eventfd(
        0,
        EFD_NONBLOCK | EFD_CLOEXEC);

    if (notify_fd_ == -1)
    {
        throw std::system_error(
            errno,
            std::generic_category(),
            "eventfd");
    }
}

CompletionQueue::~CompletionQueue()
{
    if (notify_fd_ != -1)
    {
        close(notify_fd_);
    }
}

int CompletionQueue::fd() const noexcept
{
    return notify_fd_;
}

void CompletionQueue::push(
    Completion completion) noexcept
{
    {
        std::lock_guard<std::mutex> lock(mutex_);

        completions_.push(std::move(completion));
        if (metrics_) peak_ = std::max(peak_, completions_.size());
    }

    // Notify Reactor
    std::uint64_t value = 1;

    while (true)
    {
        ssize_t n = write(
            notify_fd_,
            &value,
            sizeof(value));

        if (n == sizeof(value))
            return;

        if (n == -1 && errno == EINTR)
            continue;

        // Counter đầy nghĩa là eventfd
        // đã ở trạng thái readable.
        if (n == -1 && errno == EAGAIN)
            return;

        // Lỗi notification bất thường.
        std::terminate();
    }
}

bool CompletionQueue::consume_signal() noexcept
{
    std::uint64_t value = 0;

    while (true)
    {
        ssize_t n = read(
            notify_fd_,
            &value,
            sizeof(value));

        if (n == sizeof(value))
            return true;

        if (n == -1 && errno == EINTR)
            continue;

        if (n == -1 && errno == EAGAIN)
            return true;

        return false;
    }
}

std::queue<Completion> CompletionQueue::take_all()
{
    std::queue<Completion> result;

    {
        std::lock_guard<std::mutex> lock(mutex_);

        result.swap(completions_);
    }

    return result;
}
std::size_t CompletionQueue::peak_depth()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return peak_;
}
