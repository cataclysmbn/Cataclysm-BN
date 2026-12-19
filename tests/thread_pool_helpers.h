#pragma once
#ifndef CATA_TESTS_THREAD_POOL_HELPERS_H
#    define CATA_TESTS_THREAD_POOL_HELPERS_H

#    include <future>
#    include <latch>
#    include <vector>

/// Keeps @p count pool workers busy until release(), or for 60 s at most. Code under test that
/// waits for a busy worker then finishes late instead of hanging, and release() reports it.
class busy_workers {
public:
    explicit busy_workers(unsigned int count);
    ~busy_workers() { release(); }

    /// Releases the workers. Returns true when one of them waited the full 60 s.
    auto release() -> bool;

private:
    std::latch started_;
    std::promise<void> release_;
    std::shared_future<void> released_ = release_.get_future().share();
    std::vector<std::future<bool>> timed_out_;
};

#endif // CATA_TESTS_THREAD_POOL_HELPERS_H
