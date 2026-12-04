#include "math/rng.h"

#include "game/calendar.h"
#include "math/weighted_list.h"
#include "units/units.h"
#include "utils/cata_utility.h"

#include <chrono>
#include <cmath>
#include <utility>

auto rng_bits() -> unsigned int {
    // Whole uint range.
    static std::uniform_int_distribution<unsigned int> rng_uint_dist;
    return rng_uint_dist(rng_get_engine());
}

auto rng(int lo, int hi) -> int {
    static std::uniform_int_distribution<int> rng_int_dist;
    if (lo > hi) { std::swap(lo, hi); }
    return rng_int_dist(rng_get_engine(), std::uniform_int_distribution<>::param_type(lo, hi));
}

auto rng_float(double lo, double hi) -> double {
    static std::uniform_real_distribution<double> rng_real_dist;
    if (lo > hi) { std::swap(lo, hi); }
    return rng_real_dist(rng_get_engine(), std::uniform_real_distribution<>::param_type(lo, hi));
}

auto random_direction() -> units::angle { return rng_float(0_pi_radians, 2_pi_radians); }

auto normal_roll(double mean, double stddev) -> double {
    // std::normal_distribution requires stddev > 0
    if (stddev <= 0.0) { return mean; }
    static std::normal_distribution<double> rng_normal_dist;
    return rng_normal_dist(rng_get_engine(), std::normal_distribution<>::param_type(mean, stddev));
}

auto exponential_roll(double lambda) -> double {
    static std::exponential_distribution<double> rng_exponential_dist;
    return rng_exponential_dist(
        rng_get_engine(), std::exponential_distribution<>::param_type(lambda));
}

auto rng_exponential(double min, double mean) -> double {
    const double adjusted_mean = mean - min;
    if (adjusted_mean <= 0.0) { return 0.0; }
    // lambda = 1 / mean
    return min + exponential_roll(1.0 / adjusted_mean);
}

auto one_in(int chance) -> bool { return (chance <= 1 || rng(0, chance - 1) == 0); }

auto one_turn_in(const time_duration& duration) -> bool { return one_in(to_turns<int>(duration)); }

auto x_in_y(double x, double y) -> bool { return rng_float(0.0, 1.0) <= x / y; }

auto check(units::probability p) -> bool {
    return rng(0, 1000000 - 1) < units::to_one_in_million(p);
}

auto dice(int number, int sides) -> int {
    int ret = 0;
    for (int i = 0; i < number; i++) { ret += rng(1, sides); }
    return ret;
}

// probabilistically round a double to an int
// 1.3 has a 70% chance of rounding to 1, 30% chance to 2.
auto roll_remainder(double value) -> int {
    double integ;
    double frac = modf(value, &integ);
    if (value > 0.0 && value > integ && x_in_y(frac, 1.0)) {
        integ++;
    } else if (value < 0.0 && value < integ && x_in_y(-frac, 1.0)) {
        integ--;
    }

    return integ;
}

// http://www.cse.yorku.ca/~oz/hash.html
// for world seeding.
auto djb2_hash(const unsigned char* input) -> int {
    unsigned int hash = 5381;
    unsigned char c = *input++;
    while (c != '\0') {
        hash = ((hash << 5) + hash) + c; /* hash * 33 + c */
        c = *input++;
    }
    return hash;
}

auto rng_normal(double lo, double hi) -> double {
    if (lo > hi) { std::swap(lo, hi); }

    const double stddev = (hi - lo) / 4;
    double val = normal_roll((hi + lo) / 2, stddev);
    return clamp(val, lo, hi);
}

// Main-thread global engine (default, time-seeded).
static auto main_rng_engine() -> cata_default_random_engine& {
    // NOLINTNEXTLINE(cata-determinism)
    static cata_default_random_engine eng(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    return eng;
}

// Per-worker-thread engine.  Inactive (flag=false) on the main thread.
// NOLINTNEXTLINE(cata-determinism)
static thread_local bool tl_is_worker = false;
// NOLINTNEXTLINE(cata-determinism)
static thread_local cata_default_random_engine tl_worker_engine;

auto rng_get_engine() -> cata_default_random_engine& {
    if (tl_is_worker) { return tl_worker_engine; }
    return main_rng_engine();
}

void rng_set_engine_seed(unsigned int seed) {
    if (seed != 0) { main_rng_engine().seed(seed); }
}

void rng_set_worker_seed(unsigned int seed) {
    tl_is_worker = true;
    tl_worker_engine.seed(seed);
}

namespace weighted_list_detail {
auto gen_rand_i() -> unsigned int { return rng_bits(); }
} // namespace weighted_list_detail
