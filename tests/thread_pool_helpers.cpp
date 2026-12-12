#include "thread_pool_helpers.h"

#include "thread_pool.h"

#include <algorithm>
#include <chrono>
#include <utility>

busy_workers::busy_workers(const unsigned int count): started_(count) {
    for (auto i = 0U; i < count; ++i) {
        timed_out_.push_back(get_thread_pool().submit_returning([this, released = released_] {
            started_.count_down();
            return released.wait_for(std::chrono::seconds(60)) == std::future_status::timeout;
        }));
    }
    started_.wait();
}

auto busy_workers::release() -> bool {
    if (timed_out_.empty()) { return false; }
    release_.set_value();
    // Call get() on every future so that every worker is done on return.
    return std::ranges::count_if(std::exchange(timed_out_, {}), [](auto& f) { return f.get(); })
         > 0;
}
