#pragma once

#include "math/point.h"

#include <cstdint>
#include <string_view>

/// One step of splitmix64: close inputs give unrelated outputs. Use it for numbers that depend
/// only on a seed and an input, without an engine.
auto splitmix64(std::uint64_t x) -> std::uint64_t;

/// The place of a piece of work, for `rng_seed`.
struct rng_seed_options {
    /// The parent seed, for example the world seed.
    unsigned int seed = 0;
    /// The number of earlier attempts at the same work. Another attempt gets another seed.
    int attempt = 0;
    /// The id of the dimension. The same position in another dimension gets another seed.
    std::string_view dimension = "";
    /// The position of the work, for example of an overmap.
    tripoint pos = {};
    /// The kind of work. Two kinds of work at one position get other seeds.
    int purpose = 0;
};

/// A seed for work at one place, the same on any thread and in any order.
auto rng_seed(const rng_seed_options& opts) -> unsigned int;
