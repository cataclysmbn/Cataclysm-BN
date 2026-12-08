#include "avatar.h"
#include "bionics.h"
#include "catch/catch.hpp"
#include "consumption.h"
#include "effect.h"
#include "item.h"
#include "itype.h"
#include "map/map.h"
#include "mutation.h"
#include "state_helpers.h"

#include <algorithm>

namespace consumption_test {

static const bionic_id bio_digestion("bio_digestion");
static const efftype_id effect_foodpoison("foodpoison");
static const trait_id trait_POISRESIST("POISRESIST");
static const trait_id trait_EATDEAD("EATDEAD");

// Doesn't test the chance to get "real" poisoned; that depends on deterministically
// manipulating RNG and I don't want to figure that out yet.
TEST_CASE("consume_poison", "[consumption]") {
    item test_poison{};
    avatar test_consumer{};

    SECTION("not poison") {
        test_poison.poison = 0;
        consume_poison(test_consumer, test_poison);
        bool is_poisoned = static_cast<bool>(test_consumer.get_effect(effect_foodpoison));

        CHECK(!is_poisoned);
    }

    SECTION("is poison") {
        test_poison.poison = 10;

        SECTION("vulnerable") {
            consume_poison(test_consumer, test_poison);

            bool is_poisoned = static_cast<bool>(test_consumer.get_effect(effect_foodpoison));
            CHECK(is_poisoned);
        }

        SECTION("immune") {
            SECTION("POISRESIST trait") {
                test_consumer.set_mutation(trait_POISRESIST);
                consume_poison(test_consumer, test_poison);

                bool is_poisoned = static_cast<bool>(test_consumer.get_effect(effect_foodpoison));
                CHECK(!is_poisoned);
            }

            SECTION("EATDEAD trait") {
                test_consumer.set_mutation(trait_EATDEAD);
                consume_poison(test_consumer, test_poison);

                bool is_poisoned = static_cast<bool>(test_consumer.get_effect(effect_foodpoison));
                CHECK(!is_poisoned);
            }

            SECTION("bio_digestion bionic") {
                test_consumer.add_bionic(bio_digestion);
                consume_poison(test_consumer, test_poison);

                bool is_poisoned = static_cast<bool>(test_consumer.get_effect(effect_foodpoison));
                CHECK(!is_poisoned);
            }
        }
    }
}

/// Checks that eating food runs its use action when the food can also feed pets.
/// test_honeycomb has the HONEYCOMB and PETFOOD use actions, as honeycomb does. HONEYCOMB drops
/// 2 wax at your feet.
/// Mycus fruit has MYCUS and PETFOOD, and MYCUS crosses the Mycus threshold.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/11051
TEST_CASE("eating_honeycomb_drops_wax", "[consumption]") {
    clear_all_state();
    auto& u = get_avatar();
    auto& honeycomb = *item::spawn_temporary("test_honeycomb");
    REQUIRE(honeycomb.type->can_use("PETFOOD"));

    REQUIRE(u.eat(honeycomb, true));

    const auto items = get_map().i_at(u.bub_pos());
    const auto wax = std::ranges::fold_left(items, 0, [](int sum, const item* it) {
        return sum + (it->typeId() == itype_id("wax") ? it->count() : 0);
    });
    CHECK(wax == 2);
}

} // namespace consumption_test
