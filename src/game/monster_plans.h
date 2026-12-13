#pragma once

#include "monster.h"
#include "monster_plan.h"

#include <span>
#include <utility>
#include <vector>

/// Sorts @p monsters by their distance to the avatar. Monsters at the same distance keep their
/// order, so the result is the same with any standard library.
auto sort_by_distance(std::vector<std::pair<int, monster*>>& monsters) -> void;

/// Input of compute_monster_plans().
struct monster_plans_options {
    /// The monsters to plan for, in turn order.
    std::span<monster* const> monsters;
    /// The game state that each plan reads.
    monster::compute_plan_context context;
    /// Draw it from the game engine on the main thread.
    unsigned int seed = 0;
    /// Plan on the thread pool.
    bool parallel = false;
};

/// The plan of each monster in @p opts.monsters, in the same order. Plan i draws random numbers
/// from a seed made from opts.seed and i, so the plans are the same on any thread, with or
/// without opts.parallel.
auto compute_monster_plans(const monster_plans_options& opts) -> std::vector<monster_plan_t>;
