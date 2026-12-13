#include "game/monster_plans.h"

#include "cached_options.h"
#include "math/rng_scope.h"
#include "math/rng_seed.h"
#include "rng.h"
#include "thread_pool.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

auto sort_by_distance(std::vector<std::pair<int, monster*>>& monsters) -> void {
    std::ranges::stable_sort(monsters, {}, &std::pair<int, monster*>::first);
}

auto compute_monster_plans(const monster_plans_options& opts) -> std::vector<monster_plan_t> {
    auto plans = std::vector<monster_plan_t>(opts.monsters.size());
    const auto plan = [&](const std::size_t index) {
        const auto key = static_cast<std::uint64_t>(opts.seed) << 32 | index;
        const auto scope = rng_scope(static_cast<unsigned int>(splitmix64(key)));
        plans[index] = opts.monsters[index]->compute_plan(opts.context);
    };
    if (opts.parallel) {
        // A small chunk size gives the pool a queue of small tasks. A worker that finishes a cheap
        // monster takes the next chunk and does not wait behind a costly monster.
        parallel_for_chunked(
            0, static_cast<int>(plans.size()), monster_plan_chunk_size,
            [&](const int index) { plan(static_cast<std::size_t>(index)); });
    } else {
        for (auto index = std::size_t{0}; index < plans.size(); ++index) { plan(index); }
    }
    return plans;
}
