#include "overmapbuffer_registry.h"

// Include the full definitions so unique_ptr destructors can be instantiated
// in this translation unit only.
#include "overmap.h"
#include "overmapbuffer.h"
#include "thread_pool.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <ranges>
#include <string>
#include <vector>

// Registry class — defined here, never exposed in a header.
// Prevents MSVC from eagerly validating the destructor chain
// (unique_ptr<overmapbuffer> → ~overmapbuffer → unique_ptr<overmap> → ~overmap)
// in translation units where overmap is an incomplete type.

namespace {

auto primary_dimension_id() -> dimension_id { return dimension_id(); }

class overmapbuffer_registry {
public:
    overmapbuffer_registry() {
        // Eagerly create the primary dimension slot.
        auto primary = std::make_unique<overmapbuffer>();
        primary->set_dimension_id(primary_dimension_id());
        buffers_.emplace(primary_dimension_id(), std::move(primary));
    }
    ~overmapbuffer_registry() = default;

    // Non-copyable
    overmapbuffer_registry(const overmapbuffer_registry&) = delete;
    auto operator=(const overmapbuffer_registry&) -> overmapbuffer_registry& = delete;

    auto get(const dimension_id& dim_id) -> overmapbuffer& {
        auto it = buffers_.find(dim_id);
        if (it == buffers_.end()) {
            auto buf = std::make_unique<overmapbuffer>();
            buf->set_dimension_id(dim_id);
            auto result = buffers_.emplace(dim_id, std::move(buf));
            it = result.first;
        }
        return *it->second;
    }

    auto has_any_loaded(const dimension_id& dim_id) const -> bool {
        return buffers_.count(dim_id) > 0;
    }

    auto unload_dimension(const dimension_id& dim_id) -> void { buffers_.erase(dim_id); }

    auto for_each(const std::function<void(const dimension_id&, overmapbuffer&)>& fn) -> void {
        for (auto& kv : buffers_) { fn(kv.first, *kv.second); }
    }

    auto primary() -> overmapbuffer& { return get(primary_dimension_id()); }

private:
    std::map<dimension_id, std::unique_ptr<overmapbuffer>> buffers_;
};

auto registry() -> overmapbuffer_registry& {
    static overmapbuffer_registry instance;
    return instance;
}

} // namespace

auto get_overmapbuffer(const dimension_id& dim_id) -> overmapbuffer& {
    return registry().get(dim_id);
}

auto has_any_overmapbuffer(const dimension_id& dim_id) -> bool {
    return registry().has_any_loaded(dim_id);
}

auto unload_overmapbuffer_dimension(const dimension_id& dim_id) -> void {
    registry().unload_dimension(dim_id);
}

void for_each_overmapbuffer(const std::function<void(const dimension_id&, overmapbuffer&)>& fn) {
    registry().for_each(fn);
}

auto get_primary_overmapbuffer() -> overmapbuffer& { return registry().primary(); }

dimension_id g_active_dimension_id; // default "" = overworld (primary)

auto get_active_overmapbuffer() -> overmapbuffer& { return registry().get(g_active_dimension_id); }

auto save_all_overmapbuffers() -> void {
    // Save the overmaps of all dimensions in one parallel_for, so that dimensions with one
    // overmap each also save in parallel. Each overmap writes to its own files.
    struct dimension_overmap {
        dimension_id dim_id;
        overmap* om;
    };
    auto loaded = std::vector<dimension_overmap>{};
    for_each_overmapbuffer([&](const dimension_id& dim_id, overmapbuffer& buf) {
        std::ranges::transform(buf.loaded_overmaps(), std::back_inserter(loaded), [&](overmap* om) {
            return dimension_overmap{.dim_id = dim_id, .om = om};
        });
    });
    parallel_for(0, static_cast<int>(loaded.size()), [&](int i) {
        loaded[i].om->save(loaded[i].dim_id);
    });
}
