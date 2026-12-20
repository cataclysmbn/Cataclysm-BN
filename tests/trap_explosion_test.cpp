#include "catch/catch.hpp"
#include "trap.h"

TEST_CASE("explosive traps load explosion data from JSON", "[trap][explosion]") {
    SECTION("land mine") {
        const trap& tr = trap_str_id("tr_landmine").obj();
        CHECK(static_cast<bool>(tr.explosion));
        CHECK(tr.explosion.damage == 40);
        CHECK(tr.explosion.radius == 2.0f);
        REQUIRE(tr.explosion.fragment);
        CHECK(tr.explosion.fragment->range == 8);
    }

    SECTION("buried land mine") {
        CHECK(static_cast<bool>(trap_str_id("tr_landmine_buried")->explosion));
    }

    SECTION("booby trap") { CHECK(static_cast<bool>(trap_str_id("tr_boobytrap")->explosion)); }
}
