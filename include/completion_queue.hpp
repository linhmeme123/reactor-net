#pragma once

#include <cstdint>
#include <vector>
#include <queue>
#include <mutex>

struct Completion
{
    std::uint64_t connection_id;
    std::vector<std::uint8_t> response;
};

class CompletionQueue
{
public:
    explicit CompletionQueue(bool metrics = false);

    ~CompletionQueue();

    CompletionQueue(const CompletionQueue &) = delete;

    CompletionQueue &operator=(
        const CompletionQueue &) = delete;

    int fd() const noexcept;

    void push(Completion completion) noexcept;

    bool consume_signal() noexcept;

    std::queue<Completion> take_all();
    std::size_t peak_depth();

private:
    int notify_fd_ = -1;

    std::queue<Completion> completions_;

    std::mutex mutex_;
    bool metrics_;
    std::size_t peak_ = 0;
};