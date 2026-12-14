#include "cata_utility.h"
#include "catch/catch.hpp"
#include "math/rng_scope.h"
#include "math/rng_seed.h"
#include "rng.h"
#include "test_statistics.h"

#include <functional>
#include <optional>
#include <string_view>
#include <vector>

static void check_remainder(float proportion) {
    statistics<float> stats;
    const epsilon_threshold target_range{proportion, 0.05};
    do {
        stats.add(roll_remainder(proportion));
    } while (stats.n() < 100 || stats.uncertain_about(target_range));
    INFO("Goal: " << proportion);
    INFO("Result: " << stats.avg());
    INFO("Samples: " << stats.n());
    CHECK(stats.test_threshold(target_range));
}

TEST_CASE("roll_remainder_distribution", "[.]") {
    check_remainder(0.0);
    check_remainder(0.01);
    check_remainder(-0.01);
    check_remainder(1.5);
    check_remainder(-1.5);
    check_remainder(1.75);
    check_remainder(-1.75);
    check_remainder(1.1);
    check_remainder(-1.1);
    check_remainder(1.0);
    check_remainder(-1.0);
    check_remainder(10.0);
    check_remainder(-10.0);
    check_remainder(10.5);
    check_remainder(-10.5);
}

static void check_x_in_y(double x, double y) {
    statistics<bool> stats(Z99_999_9);
    const epsilon_threshold target_range{x / y, 0.05};
    do { stats.add(x_in_y(x, y)); } while (stats.n() < 100 || stats.uncertain_about(target_range));
    INFO("Goal: " << x << " / " << y << " ( " << x / y << " )");
    INFO("Result: " << stats.avg());
    INFO("Samples: " << stats.n());
    CHECK(stats.test_threshold(target_range));
}

TEST_CASE("x_in_y_distribution", "[.]") {
    float y_increment = 0.01;
    for (float y = 0.1; y < 500.0; y += y_increment) {
        y_increment *= 1.1;
        float x_increment = 0.1;
        // NOLINTNEXTLINE(clang-analyzer-security.FloatLoopCounter)
        for (float x = 0.1; x < y; x += x_increment) {
            check_x_in_y(x, y);
            x_increment *= 1.1;
        }
    }
}

TEST_CASE("random_entry_preserves_constness") {
    const std::vector<int> v0{4321};
    int i0 = *random_entry_opt(v0);
    CHECK(i0 == 4321);

    std::vector<int> v1{1234};
    int& i1 = *random_entry_opt(v1);
    CHECK(i1 == 1234);
    i1 = 5678;
    CHECK(v1[0] == 5678);
}

TEST_CASE("normal_roll returns the mean when stddev is zero or negative", "[rng]") {
    // The default region sets "apartment_sigma": 0. Builds with _GLIBCXX_ASSERTIONS abort
    // when std::normal_distribution gets stddev 0 (#10582). Other builds draw from the engine,
    // so check that the next rng_bits() matches a fresh engine with the same seed.
    rng_set_engine_seed(1);
    CHECK(normal_roll(90, 0) == 90);
    CHECK(normal_roll(90, -20) == 90);
    const auto next_bits = rng_bits();
    rng_set_engine_seed(1);
    CHECK(rng_bits() == next_bits);
}

TEST_CASE("rng_normal returns the bound when both bounds are equal", "[rng]") {
    CHECK(rng_normal(5, 5) == 5);
}

/// Rolls once in each of two scopes with seed 42, and checks that both rolls are equal. Overmaps
/// generate in scopes seeded from their location. A distribution shared between rolls keeps a
/// second value and gives it to the next roll.
TEST_CASE("gives_the_same_normal_roll_from_the_same_engine_state", "[rng]") {
    const auto roll = [] {
        const auto scope = rng_scope(42);
        return normal_roll(0, 1);
    };
    CHECK(roll() == roll());
}

/// Draws a number in an rng_gfx_engine() scope, and checks that the game engine does not change.
/// Curses and tiles redraw a different number of times.
TEST_CASE("draws_for_presentation_do_not_change_the_game_rng", "[rng]") {
    const auto restore_rng = restore_on_out_of_scope(rng_get_engine());
    rng_set_engine_seed(1234);
    {
        const auto scope = rng_scope(rng_gfx_engine());
        rng(0, 9);
    }
    // NOLINTNEXTLINE(cata-determinism,bugprone-random-generator-seed)
    CHECK(rng_get_engine() == cata_default_random_engine(1234));
}

/// Checks that the same input gives the same seed, that another dimension at the same
/// coordinates gives another seed, that swapped coordinates {1, 2, 0} and {2, 1, 0} give
/// other seeds, that seed 7 at attempt 1 differs from seed 7 at attempt 0 and from seed 8 at
/// attempt 0, and that purpose 1 at a position differs from purpose 0 there.
/// Overmaps and maps use these seeds.
TEST_CASE("gives_another_seed_for_another_dimension_position_attempt_or_purpose", "[rng]") {
    const auto seed = [](const std::string_view dimension, const tripoint& pos) {
        return rng_seed({.seed = 7, .dimension = dimension, .pos = pos});
    };
    CHECK(seed("", {1, 2, 0}) == seed("", {1, 2, 0}));
    CHECK(seed("", {1, 2, 0}) != seed("pocket", {1, 2, 0}));
    CHECK(seed("", {1, 2, 0}) != seed("", {2, 1, 0}));
    const auto seed_at = [](const unsigned int parent, const int attempt) {
        return rng_seed({.seed = parent, .attempt = attempt});
    };
    CHECK(seed_at(7, 1) != seed_at(7, 0));
    CHECK(seed_at(7, 1) != seed_at(8, 0));
    CHECK(rng_seed({.seed = 7, .pos = {1, 2, 0}, .purpose = 1}) != seed("", {1, 2, 0}));
}

/// Seeds the main engine with 1234, and peeks inside an rng_scope(42) and outside it. Both peeks
/// give the next value of the main engine, and the main engine stays at its seed. A replay records
/// this value at each key read, also inside the presentation scope of a redraw.
TEST_CASE("peeks_the_main_engine_without_advancing_it", "[rng]") {
    const auto restore_rng = restore_on_out_of_scope(rng_get_engine());
    rng_set_engine_seed(1234);
    const auto next = cata_default_random_engine(1234)();
    {
        const auto scope = rng_scope(42);
        CHECK(rng_peek() == next);
    }
    CHECK(rng_peek() == next);
    CHECK(rng_get_engine() == cata_default_random_engine(1234));
}
