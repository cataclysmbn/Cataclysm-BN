#include "../src/map/map.h"
#include "avatar.h"
#include "catch/catch.hpp"
#include "game.h"
#include "item.h"
#include "item/material.h"
#include "item_factory.h"
#include "itype.h"
#include "player.h"
#include "player_helpers.h"
#include "salvage.h"
#include "type_id.h"
#include "utils/string_id.h"

#include <memory>

namespace salvage {
extern std::unordered_map<material_id, std::set<quality_id>> salvage_material_quality_dictionary;
extern std::set<material_id> all_salvagable_materials;
} // namespace salvage

namespace {

auto cut_up_yields(const std::string& target) -> void {
    map& here = get_map();
    player& you = get_avatar();
    clear_avatar();
    // Nominal dex to avoid yield penalty.
    you.dex_cur = 12;
    // guy.set_skill_level( skill_id( "fabrication" ), 10 );
    here.i_at(you.bub_pos()).clear();

    CAPTURE(target);
    detached_ptr<item> cut_up_target = item::spawn(target);
    detached_ptr<item> tool = item::spawn("toolbox_workshop");

    const std::vector<material_id>& target_materials = cut_up_target->made_of();
    units::mass smallest_yield_mass = units::mass_max;
    for (const material_id& mater : target_materials) {
        if (const std::optional<itype_id> item_id = mater->salvaged_into()) {
            smallest_yield_mass = std::min(smallest_yield_mass, item_id->obj().weight);
        }
    }
    REQUIRE(smallest_yield_mass != units::mass_max);

    units::mass cut_up_target_mass = cut_up_target->weight();
    item& item_to_cut = *cut_up_target;
    material_id_list madeof = cut_up_target->made_of();
    here.add_item_or_charges(you.bub_pos(), std::move(cut_up_target));

    REQUIRE(smallest_yield_mass <= cut_up_target_mass);

    salvage::complete_salvage(you, item_to_cut, you.abs_pos());

    map_stack salvaged_items = here.i_at(you.bub_pos());
    const units::mass salvaged_mass = std::accumulate(
        salvaged_items.begin(), salvaged_items.end(), 0_gram,
        [](const units::mass acc, const item* salvage) { return acc + salvage->weight(); });

    CHECK(salvaged_mass <= cut_up_target_mass);
    CHECK(salvaged_mass >= 0_milligram);
    for (auto* item : salvaged_items) {
        CHECK(item->made_of().size() == 1);
        auto material = item->made_of().front();
        CHECK(salvage::all_salvagable_materials.contains(material));
        bool has_quality = false;
        for (auto& q : tool->get_qualities()) {
            if (salvage::salvage_material_quality_dictionary[material].contains(q.first)) {
                has_quality = true;
                break;
            }
        }
        CHECK(has_quality);
        CHECK(std::ranges::contains(madeof, material));
    }
}
} // namespace

TEST_CASE("cut_up_yields") {
    cut_up_yields("blanket");
    cut_up_yields("backpack_hiking");
    cut_up_yields("boxpack");
    cut_up_yields("case_violin");
    cut_up_yields("down_mattress");
    cut_up_yields("plastic_boat_hull");
    cut_up_yields("bunker_coat");
    cut_up_yields("bunker_pants");
    cut_up_yields("kevlar");
    cut_up_yields("touring_suit");
    cut_up_yields("dress_wedding");
    cut_up_yields("wetsuit");
    cut_up_yields("wetsuit_booties");
    cut_up_yields("wetsuit_hood");
    cut_up_yields("wetsuit_spring");
    cut_up_yields("peacoat");
    cut_up_yields("log");
    cut_up_yields("stick");
    cut_up_yields("stick_long");
    cut_up_yields("tazer");
    cut_up_yields("control_laptop");
    cut_up_yields("voltmeter");
    cut_up_yields("eink_tablet_pc");
    cut_up_yields("camera");
    cut_up_yields("cell_phone");
    cut_up_yields("laptop");
    cut_up_yields("radio");
    cut_up_yields("under_armor");
    cut_up_yields("acidchitin_armor_small_quadruped");
    cut_up_yields("chitin_armor_small_quadruped");
    cut_up_yields("leather_armor_small_quadruped");
    cut_up_yields("leatherbone_armor_small_quadruped");
    cut_up_yields("kevlar_armor_small_quadruped");
    cut_up_yields("rubber_armor_small_quadruped");
}

TEST_CASE("cut_up_yields_all", "[.]") {
    int i = 0;
    for (const itype* itp : item_controller->all()) {
        i++;
        SECTION(string_format("Item number %d", i)) { cut_up_yields(itp->get_id().str()); }
    }
}

/// Checks the count and damage of salvaged items. Cut up a minireactor (about 22 alloy sheets,
/// which do not stack) and a cotton blanket (rags, which stack). Expect 2 or more units of the
/// yield item on the tile, all with no damage. A past bug gave the yield count to spawn_an_item as
/// charges and 1 as damage, and dropped 1 damaged alloy sheet.
TEST_CASE("drops_full_undamaged_salvage_yield", "[salvage]") {
    struct salvage_case {
        const char* target;
        const char* yield;
    };
    for (const auto& c :
         {salvage_case{.target = "minireactor", .yield = "alloy_sheet"},
          salvage_case{.target = "test_cotton_blanket", .yield = "rag"}}) {
        CAPTURE(c.target);
        clear_avatar();
        auto& here = get_map();
        auto& you = get_avatar();
        you.dex_cur = 20;
        here.i_at(you.bub_pos()).clear();
        auto to_cut = item::spawn(c.target);
        auto& cut = *to_cut;
        here.add_item_or_charges(you.bub_pos(), std::move(to_cut));
        salvage::complete_salvage(you, cut, you.abs_pos());

        auto count = 0;
        for (const auto* it : here.i_at(you.bub_pos())) {
            CHECK(it->typeId() == itype_id(c.yield));
            CHECK(it->damage() == 0);
            count += it->count();
        }
        CHECK(count >= 2);
    }
}

/// Checks that the player can salvage a tool with an installed UPS conversion mod and gets the mod
/// back. Before the fix, try_salvage refused every item with contents, and a UPS mod counts as
/// contents. complete_salvage gives removable contents back to the player before it destroys the
/// item. A voltmeter with battery_ups must pass try_salvage, and the player must have the mod
/// after salvage. A backpack that holds a rock must still fail.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/8919
TEST_CASE("salvages_a_tool_with_a_ups_mod", "[salvage]") {
    clear_avatar();
    auto& here = get_map();
    auto& you = get_avatar();
    here.i_at(you.bub_pos()).clear();
    auto q_cache = salvage::quality_cache{};
    for (const auto& q : item::spawn_temporary("toolbox_workshop")->get_qualities()) {
        q_cache[q.first][q.second] = 1;
    }

    auto filled = item::spawn("backpack");
    filled->put_in(item::spawn("rock"));
    CHECK_FALSE(salvage::try_salvage(*filled, q_cache).success());

    auto modded = item::spawn("voltmeter");
    modded->put_in(item::spawn("battery_ups"));
    REQUIRE(salvage::try_salvage(*modded, q_cache).success());
    auto& to_cut = *modded;
    here.add_item_or_charges(you.bub_pos(), std::move(modded));
    salvage::complete_salvage(you, to_cut, you.abs_pos());

    CHECK(you.has_amount(itype_id("battery_ups"), 1));
}
