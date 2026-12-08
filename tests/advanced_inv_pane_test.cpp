#include "advanced_inv_pane.h"
#include "catch/catch.hpp"
#include "item.h"

#include <vector>

/// Checks that the page keys in the advanced inventory stop at the first or last item.
/// Before the fix, a page jump past either end wrapped to the other end of the list. The test
/// fills a pane with a category header and 3 rocks. It pages down from the first rock and up from
/// the last rock by 10 entries. A single step up from the first rock must still wrap to the last
/// rock.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/7460
TEST_CASE("stops_advanced_inventory_page_keys_at_the_list_ends", "[advanced_inventory][ui]") {
    auto rocks = std::vector<detached_ptr<item>>();
    for (auto i = 0; i < 3; ++i) { rocks.push_back(item::spawn("rock")); }
    auto pane = advanced_inventory_pane();
    pane.items.emplace_back(&rocks.front()->get_category());
    for (auto i = 0; i < 3; ++i) {
        pane.items.emplace_back(rocks[i].get(), i, 1, AIM_INVENTORY, false);
    }
    pane.index = 1;

    pane.scroll_by(+10);
    CHECK(pane.index == 3);
    pane.scroll_by(-10);
    CHECK(pane.index == 1);
    pane.scroll_by(-1);
    CHECK(pane.index == 3);
}
