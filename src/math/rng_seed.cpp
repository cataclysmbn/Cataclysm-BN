#include "math/rng_seed.h"

#include <cstdint>
#include <initializer_list>

auto splitmix64(std::uint64_t x) -> std::uint64_t {
    x += 0x9e3779b97f4a7c15;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9;
    x = (x ^ (x >> 27)) * 0x94d049bb133111eb;
    return x ^ (x >> 31);
}

auto rng_seed(const rng_seed_options& opts) -> unsigned int {
    const auto mix = [](std::uint64_t h, std::uint64_t v) { return splitmix64(h + v); };
    auto h = mix(mix(opts.seed, 0), static_cast<std::uint32_t>(opts.attempt));
    for (const auto c : opts.dimension) { h = mix(h, static_cast<unsigned char>(c)); }
    for (const auto v : {opts.pos.x, opts.pos.y, opts.pos.z, opts.purpose}) {
        h = mix(h, static_cast<std::uint32_t>(v));
    }
    return static_cast<unsigned int>(h);
}
