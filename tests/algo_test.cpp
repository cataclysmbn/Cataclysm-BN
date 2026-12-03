#pragma GCC diagnostic ignored "-Wunused-macros"
#define CATCH_CONFIG_ENABLE_PAIR_STRINGMAKER
#include "catch/catch.hpp"
#include "utils/algo.h"

#include <algorithm>
#include <map>
#include <ranges>
#include <unordered_map>
#include <vector>

static void check_cycle_finding(
    std::unordered_map<int, std::vector<int>>& g, std::vector<std::vector<int>>& expected) {
    CAPTURE(g);
    std::vector<std::vector<int>> loops = cata::find_cycles(g);
    // Canonicalize the list of loops by rotating each to be lexicographically
    // least and then sorting.
    for (std::vector<int>& loop : loops) {
        auto min = std::ranges::min_element(loop);
        std::ranges::rotate(loop, min);
    }
    std::ranges::sort(loops);
    CHECK(loops == expected);
}

TEST_CASE("find_cycles_small") {
    std::unordered_map<int, std::vector<int>> g = {
        {0, {1}},
        {1, {0}},
    };
    std::vector<std::vector<int>> expected = {
        {0, 1},
    };
    check_cycle_finding(g, expected);
}
TEST_CASE("find_cycles") {
    std::unordered_map<int, std::vector<int>> g = {
        {0, {0, 1}},
        {1, {0, 2, 3, 17}},
        {2, {1}},
        {3, {}},
    };
    std::vector<std::vector<int>> expected = {
        {0},
        {0, 1},
        {1, 2},
    };
    check_cycle_finding(g, expected);
}
struct foo {
    int i;
    auto value() const -> int { return i; }
    auto operator<=>(const foo&) const = default;
};

struct fold_accumulator {
    int total = 0;
    auto add(int value) && -> fold_accumulator {
        total += value;
        return *this;
    }
};

TEST_CASE("sort_by_rating", "[algo]") {
    auto input = std::vector{foo{3}, foo{1}, foo{2}};

    cata::sort_by_rating(input.begin(), input.end(), &foo::value);

    CHECK(input == std::vector{foo{1}, foo{2}, foo{3}});
}

TEST_CASE("group_by", "[algo]") {
    auto input = std::vector{foo{1}, foo{2}, foo{3}};

    auto output = cata::group_by(input, &foo::i);

    CHECK(output[1] == std::vector{foo{1}});
    CHECK(output[2] == std::vector{foo{2}});
    CHECK(output[3] == std::vector{foo{3}});
}

TEST_CASE("flat_map", "[ranges]") {
    using namespace cata::ranges;
    auto fn = [](const int i) -> std::vector<int> { return {i, i * 2}; };

    SECTION("general case") {
        auto input = std::vector{1, 2};
        auto output = input | flat_map(fn) | std::ranges::to<std::vector>();

        CHECK(output == std::vector{1, 2, 2, 4});
    }

    SECTION("empty input") {
        auto input = std::vector<int>{};
        auto output = input | flat_map(fn) | std::ranges::to<std::vector>();

        CHECK(output.empty());
    }
}

TEST_CASE("max", "[ranges]") {
    using namespace cata::ranges;

    SECTION("general case") {
        auto input = std::vector{1, 2, 3};
        auto output = input | max();

        CHECK(output == 3);
    }

    SECTION("empty input") {
        auto input = std::vector<int>{};
        auto output = input | max();

        CHECK(!output.has_value());
    }
}

TEST_CASE("max_by", "[ranges]") {
    using namespace cata::ranges;

    SECTION("general case") {
        auto input = std::vector{foo{1}, foo{2}, foo{3}};
        auto output = input | max_by([](const foo& f) { return f.i; });

        CHECK(output.value() == foo{3});
    }

    SECTION("empty input") {
        auto input = std::vector<int>{};
        auto output = input | max_by([](int x) { return x; });

        CHECK(!output.has_value());
    }

    SECTION("reverse order selector") {
        auto input = std::vector{foo{1}, foo{2}, foo{3}};
        auto output = input | max_by([](const foo& f) { return -f.i; });

        CHECK(output.value() == foo{1});
    }

    SECTION("member function selector") {
        auto input = std::vector{foo{1}, foo{2}, foo{3}};
        auto output = input | max_by(&foo::value);

        CHECK(output.value() == foo{3});
    }

    SECTION("stored member object selector") {
        auto input = std::vector{foo{1}, foo{2}, foo{3}};
        auto by_i = max_by(&foo::i);
        auto output = input | by_i;

        CHECK(output.value() == foo{3});
    }
}

TEST_CASE("min", "[ranges]") {
    using namespace cata::ranges;

    SECTION("general case") {
        auto input = std::vector{1, 2, 3};
        auto output = input | min();

        CHECK(output == 1);
    }

    SECTION("empty input") {
        auto input = std::vector<int>{};
        auto output = input | min();

        CHECK(!output.has_value());
    }
}
TEST_CASE("fold_left", "[ranges]") {
    using namespace cata::ranges;

    auto input = std::vector{1, 2, 3};
    auto output = input | fold_left(fold_accumulator{}, &fold_accumulator::add);

    CHECK(output.total == 6);
}

TEST_CASE("min_by", "[ranges]") {
    using namespace cata::ranges;

    SECTION("general case") {
        auto input = std::vector{foo{1}, foo{2}, foo{3}};
        auto output = input | min_by([](const foo& f) { return f.i; });

        CHECK(output.value() == foo{1});
    }

    SECTION("empty input") {
        auto input = std::vector<int>{};
        auto output = input | min_by([](int x) { return x; });

        CHECK(!output.has_value());
    }

    SECTION("reverse order selector") {
        auto input = std::vector{foo{1}, foo{2}, foo{3}};
        auto output = input | min_by([](const foo& f) { return -f.i; });

        CHECK(output.value() == foo{3});
    }

    SECTION("member function selector") {
        auto input = std::vector{foo{1}, foo{2}, foo{3}};
        auto output = input | min_by(&foo::value);

        CHECK(output.value() == foo{1});
    }

    SECTION("stored member object selector") {
        auto input = std::vector{foo{1}, foo{2}, foo{3}};
        auto by_i = min_by(&foo::i);
        auto output = input | by_i;

        CHECK(output.value() == foo{1});
    }
}

/// Checks that the `for_each` callback can erase the element it gets.
/// A plain loop that erases the current `std::map` node reads freed memory on the next step.
/// Erases the even keys of {1, ..., 6} through a `keys | filter` view and expects {1, 3, 5} to
/// stay.
TEST_CASE("for_each", "[ranges]") {
    auto m = std::map<int, int>{{1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}};
    m | std::views::keys | std::views::filter([](const int k) {
        return k % 2 == 0;
    }) | cata::ranges::for_each([&](const int k) { m.erase(k); });

    CHECK(m == std::map<int, int>{{1, 0}, {3, 0}, {5, 0}});
}

TEST_CASE("complex pipeline", "[ranges]") {
    using namespace cata::ranges;

    auto dup = [](const int i) -> int { return i * 2; };
    auto is_even = [](const int i) -> bool { return i % 2 == 0; };
    auto input = std::vector{1, 2, 3};
    auto output =
        input | std::views::filter(is_even)
        | flat_map([](const int i) -> auto { return std::vector{i, i * 2}; })
        | std::views::transform(dup) | max();

    CHECK(output == 8);
}
