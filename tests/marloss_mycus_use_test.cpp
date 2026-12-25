#include "addiction.h"
#include "avatar.h"
#include "catalua/catalua_impl.h"
#include "catch/catch.hpp"
#include "color.h"
#include "event/event.h"
#include "event/event_bus.h"
#include "event/memorial_logger.h"
#include "game.h"
#include "iexamine.h"
#include "item.h"
#include "itype.h"
#include "map/map.h"
#include "map/mapdata.h"
#include "map_helpers.h"
#include "monster.h"
#include "morale_types.h"
#include "mtype.h"
#include "npc.h"
#include "options_helpers.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "type_id.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

// Test builds replace the message log with no-op stubs (tests/fake_messages.cpp), so these
// tests check state changes and game events instead of messages.

namespace {

const auto trait_MARLOSS = trait_id("MARLOSS");
const auto trait_MARLOSS_BLUE = trait_id("MARLOSS_BLUE");
const auto trait_MARLOSS_YELLOW = trait_id("MARLOSS_YELLOW");
const auto trait_MARLOSS_AVOID = trait_id("MARLOSS_AVOID");
const auto trait_THRESH_MARLOSS = trait_id("THRESH_MARLOSS");
const auto trait_THRESH_MYCUS = trait_id("THRESH_MYCUS");
const auto trait_THRESH_LIZARD = trait_id("THRESH_LIZARD");
const auto trait_M_DEPENDENT = trait_id("M_DEPENDENT");
const auto trait_MUTAGEN_AVOID = trait_id("MUTAGEN_AVOID");
const auto trait_FLEET = trait_id("FLEET");
const auto morale_marloss = morale_type("morale_marloss");
const auto effect_fungus = efftype_id("fungus");
const auto effect_sleep = efftype_id("sleep");

class event_recorder: public event_subscriber {
public:
    event_recorder() { get_event_bus().subscribe(this); }
    ~event_recorder() override { get_event_bus().unsubscribe(this); }
    event_recorder(const event_recorder&) = delete;
    auto operator=(const event_recorder&) -> event_recorder& = delete;

    void notify(const cata::event& e) override { events.push_back(e); }

    auto count(event_type type) const -> int {
        return std::ranges::count_if(events, [type](const auto& e) { return e.type() == type; });
    }

    std::vector<cata::event> events;
};

/// Resets the avatar to a plain, half-fed human with 50 radiation, standing on grass.
auto reset_avatar() -> avatar& {
    auto& you = get_avatar();
    you.clear_mutations();
    you.addictions.clear();
    you.clear_morale();
    you.clear_effects();
    you.process_effects();
    you.set_rad(50);
    you.set_pain(0);
    you.set_painkiller(0);
    you.set_stim(0);
    you.set_fatigue(0);
    you.set_thirst(0);
    you.set_healthy_mod(0);
    you.set_stored_kcal(you.max_stored_kcal() / 2);
    get_map().ter_set(you.bub_pos(), ter_id("t_grass"));
    return you;
}

auto use(avatar& you, const std::string& item_id) -> int {
    auto& it = *item::spawn_temporary(item_id);
    return it.type->invoke(you, it, you.bub_pos());
}

/// Gives the avatar intensity 1 of each Marloss addiction. Adding 50 or 60 to an existing
/// intensity 1 addiction always raises it to 2, so the tests can see which ones were added.
auto add_marloss_addictions(avatar& you) -> void {
    for (const auto type : {add_type::MARLOSS_R, add_type::MARLOSS_B, add_type::MARLOSS_Y}) {
        you.addictions.emplace_back(addiction_id_from_legacy(type), 1);
    }
}

/// Eats one item per attempt and calls `check` on the first attempt where `reached` is true.
/// Repeats up to 300 times so random outcomes are reached; fails if `reached` never holds.
template <typename Setup, typename Reached, typename Check>
auto eat_until(const std::string& item_id, Setup setup, Reached reached, Check check) -> void {
    for (auto attempt = 0; attempt < 300; attempt++) {
        auto& you = reset_avatar();
        setup(you);
        g->memorial().clear();
        use(you, item_id);
        if (reached(you)) {
            check(you);
            return;
        }
    }
    FAIL("outcome never reached");
}

auto purify_rolled(const avatar& you) -> bool { return you.get_painkiller() == 30; }

} // namespace

/// Refusals: NPCs never eat Marloss, MARLOSS_AVOID and THRESH_MYCUS refuse it, and the seed
/// asks first (query_yn answers no in test mode). A refusal uses no charges, sends no event
/// and changes nothing.
TEST_CASE("marloss_items_are_refused", "[marloss][mycus]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    event_recorder recorder;

    SECTION("npc") {
        auto& guy = spawn_npc(get_avatar().bub_pos() + point(3, 0), "test_talker");
        auto& berry = *item::spawn_temporary("marloss_berry");
        CHECK(berry.type->invoke(guy, berry, guy.bub_pos()) == 0);
        CHECK_FALSE(guy.has_trait(trait_MARLOSS));
    }
    SECTION("marloss_avoid") {
        auto& you = reset_avatar();
        you.set_mutation(trait_MARLOSS_AVOID);
        CHECK(use(you, "marloss_berry") == 0);
        CHECK(you.get_rad() == 50);
    }
    SECTION("thresh_mycus") {
        auto& you = reset_avatar();
        you.set_mutation(trait_THRESH_MYCUS);
        CHECK(use(you, "marloss_gel") == 0);
        CHECK(you.get_rad() == 50);
    }
    SECTION("seed_prompt_declined") {
        auto& you = reset_avatar();
        CHECK(use(you, "marloss_seed") == 0);
        CHECK(you.get_rad() == 50);
    }
    CHECK(recorder.count(event_type::consumes_marloss_item) == 0);
}

/// A carrier of the eaten color (or anyone past THRESH_MARLOSS) always gets the same result:
/// big morale, full kcal, addiction to the two other colors, and the consume event.
TEST_CASE("marloss_matching_color_is_a_religious_experience", "[marloss]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    event_recorder recorder;

    SECTION("red carrier eats a berry") {
        auto& you = reset_avatar();
        you.set_mutation(trait_MARLOSS);
        add_marloss_addictions(you);
        CHECK(use(you, "marloss_berry") == 1);
        CHECK(you.get_morale(morale_marloss) == 100);
        CHECK(you.get_stored_kcal() == you.max_stored_kcal());
        CHECK(you.addiction_level(addiction_id_from_legacy(add_type::MARLOSS_R)) == 1);
        CHECK(you.addiction_level(addiction_id_from_legacy(add_type::MARLOSS_B)) == 2);
        CHECK(you.addiction_level(addiction_id_from_legacy(add_type::MARLOSS_Y)) == 2);
        REQUIRE(recorder.count(event_type::consumes_marloss_item) == 1);
        CHECK(recorder.events[0].get<itype_id>("itype") == itype_id("marloss_berry"));
    }
    SECTION("threshold eats gel") {
        auto& you = reset_avatar();
        you.set_mutation(trait_THRESH_MARLOSS);
        add_marloss_addictions(you);
        CHECK(use(you, "marloss_gel") == 1);
        CHECK(you.get_morale(morale_marloss) == 100);
        CHECK(you.addiction_level(addiction_id_from_legacy(add_type::MARLOSS_R)) == 2);
        CHECK(you.addiction_level(addiction_id_from_legacy(add_type::MARLOSS_B)) == 2);
        CHECK(you.addiction_level(addiction_id_from_legacy(add_type::MARLOSS_Y)) == 1);
        CHECK(recorder.count(event_type::consumes_marloss_item) == 1);
    }
}

/// A non-carrier rolls rng(1,12): 1-3 mutate (+5 fatigue), 4-5 purify (+30 painkiller),
/// 6 purify and clear radiation, 7 satiate (full kcal), 8 vomit (throws_up event),
/// 9-12 become a carrier (MARLOSS trait). Eats 1200 berries and checks every outcome
/// lands within about 4 standard deviations of its expected count.
TEST_CASE("marloss_roll_table_distribution", "[marloss]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    event_recorder recorder;
    constexpr auto trials = 1200;
    auto counts = std::map<std::string, int>{};
    for (auto i = 0; i < trials; i++) {
        auto& you = reset_avatar();
        recorder.events.clear();
        use(you, "marloss_berry");
        if (you.get_fatigue() == 5) {
            counts["mutate"]++;
        } else if (purify_rolled(you)) {
            counts[you.get_rad() == 0 ? "purify_rad" : "purify"]++;
        } else if (you.get_stored_kcal() == you.max_stored_kcal()) {
            counts["satiate"]++;
        } else if (recorder.count(event_type::throws_up) > 0) {
            counts["vomit"]++;
        } else if (you.has_trait(trait_MARLOSS)) {
            counts["carrier"]++;
        } else {
            counts["unknown"]++;
        }
    }
    INFO("mutate " << counts["mutate"] << " purify " << counts["purify"] << " purify_rad "
                   << counts["purify_rad"] << " satiate " << counts["satiate"] << " vomit "
                   << counts["vomit"] << " carrier " << counts["carrier"]);
    CHECK(counts["unknown"] == 0);
    CHECK(counts["mutate"] == Approx(300).margin(60));
    CHECK(counts["purify"] == Approx(200).margin(55));
    CHECK(counts["purify_rad"] == Approx(100).margin(40));
    CHECK(counts["satiate"] == Approx(100).margin(40));
    CHECK(counts["vomit"] == Approx(100).margin(40));
    CHECK(counts["carrier"] == Approx(400).margin(65));
}

/// The rare outcomes of roll 9-12, and the purify roll's mutagen check, depend on the
/// eater's state. Each section eats until the outcome happens, then checks its changes.
TEST_CASE("marloss_carrier_gateway_and_rejection", "[marloss]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    event_recorder recorder;

    SECTION("becomes a carrier of the eaten color") {
        eat_until(
            "marloss_berry", add_marloss_addictions,
            [](const avatar& you) { return you.has_trait(trait_MARLOSS); },
            [](avatar& you) {
                CHECK_FALSE(you.has_addiction(addiction_id_from_legacy(add_type::MARLOSS_R)));
                CHECK(you.addiction_level(addiction_id_from_legacy(add_type::MARLOSS_B)) == 2);
                CHECK(you.addiction_level(addiction_id_from_legacy(add_type::MARLOSS_Y)) == 2);
            });
    }
    SECTION("two other colors open the gateway") {
        eat_until(
            "marloss_berry",
            [](avatar& you) {
                you.set_mutation(trait_MARLOSS_BLUE);
                you.set_mutation(trait_MARLOSS_YELLOW);
                add_marloss_addictions(you);
            },
            [](const avatar& you) { return you.has_trait(trait_THRESH_MARLOSS); },
            [&](avatar& you) {
                CHECK_FALSE(you.has_trait(trait_MARLOSS_BLUE));
                CHECK_FALSE(you.has_trait(trait_MARLOSS_YELLOW));
                CHECK(you.addictions.empty());
                CHECK(you.has_effect(effect_sleep));
                CHECK(get_map().ter(you.bub_pos()) == ter_id("t_marloss"));
                CHECK(recorder.count(event_type::crosses_marloss_threshold) == 1);
            });
    }
    SECTION("a crossed threshold rejects the marloss") {
        eat_until(
            "marloss_berry",
            [](avatar& you) {
                you.set_mutation(trait_THRESH_LIZARD);
                you.set_mutation(trait_MARLOSS_BLUE);
            },
            [](const avatar& you) { return you.has_trait(trait_MARLOSS_AVOID); },
            [](avatar& you) {
                CHECK_FALSE(you.has_trait(trait_MARLOSS_BLUE));
                CHECK(you.has_effect(effect_sleep));
                CHECK(
                    g->memorial().dump().find("Suffered Marloss Rejection.") != std::string::npos);
            });
    }
    SECTION("the purify roll removes a mutation") {
        eat_until(
            "marloss_berry", [](avatar& you) { you.set_mutation(trait_FLEET); }, purify_rolled,
            [&](avatar& you) {
                CHECK_FALSE(you.has_trait(trait_FLEET));
                CHECK(recorder.count(event_type::administers_mutagen) >= 1);
            });
    }
    SECTION("the purify roll honors MUTAGEN_AVOID") {
        eat_until(
            "marloss_berry",
            [](avatar& you) {
                you.set_mutation(trait_FLEET);
                you.set_mutation(trait_MUTAGEN_AVOID);
            },
            purify_rolled, [](avatar& you) { CHECK(you.has_trait(trait_FLEET)); });
    }
}

/// Every branch of the mycus fruit: NPCs eat it for nothing, THRESH_MARLOSS ascends to
/// THRESH_MYCUS, THRESH_MYCUS mutates toward MYCUS (2 in 3) unless M_DEPENDENT, and anyone
/// else gets sick.
TEST_CASE("mycus_fruit_branches", "[mycus]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    event_recorder recorder;

    SECTION("npc") {
        auto& guy = spawn_npc(get_avatar().bub_pos() + point(3, 0), "test_talker");
        auto& fruit = *item::spawn_temporary("mycus_fruit");
        CHECK(fruit.type->invoke(guy, fruit, guy.bub_pos()) == 1);
        CHECK_FALSE(guy.has_trait(trait_THRESH_MYCUS));
    }
    SECTION("ascension") {
        auto& you = reset_avatar();
        you.set_mutation(trait_THRESH_MARLOSS);
        add_marloss_addictions(you);
        you.add_effect(effect_fungus, 1_hours);
        CHECK(use(you, "mycus_fruit") == 1);
        CHECK(you.has_trait(trait_THRESH_MYCUS));
        CHECK_FALSE(you.has_trait(trait_THRESH_MARLOSS));
        CHECK(you.get_rad() == 0);
        CHECK(you.get_morale(morale_marloss) == 1000);
        CHECK(you.addictions.empty());
        CHECK_FALSE(you.has_effect(effect_fungus));
        CHECK(you.has_effect(effect_sleep));
        CHECK(recorder.count(event_type::crosses_mycus_threshold) == 1);
        CHECK(recorder.count(event_type::administers_mutagen) == 1);
        const auto fungal =
            std::ranges::count_if(get_map().points_in_radius(you.bub_pos(), 3), [](const auto& p) {
                return get_map().has_flag_ter("FUNGUS", p);
            });
        CHECK(fungal > 0);
    }
    SECTION("thresh_mycus mutates two times in three") {
        constexpr auto trials = 300;
        auto fed = 0;
        for (auto i = 0; i < trials; i++) {
            auto& you = reset_avatar();
            you.set_mutation(trait_THRESH_MYCUS);
            use(you, "mycus_fruit");
            fed += you.get_morale(morale_marloss) == 25 ? 1 : 0;
        }
        CHECK(fed == Approx(200).margin(35));
    }
    SECTION("m_dependent gets painkiller and stim") {
        auto& you = reset_avatar();
        you.set_mutation(trait_THRESH_MYCUS);
        you.set_mutation(trait_M_DEPENDENT);
        CHECK(use(you, "mycus_fruit") == 1);
        CHECK(you.get_painkiller() == 5);
        CHECK(you.get_stim() == 5);
        CHECK_FALSE(you.has_morale(morale_marloss));
    }
    SECTION("unadapted eater gets sick") {
        auto& you = reset_avatar();
        CHECK(use(you, "mycus_fruit") == 1);
        CHECK(you.get_healthy_mod() == -8);
        CHECK(you.get_fatigue() == 5);
        // The random mutation can make the eater vomit too.
        CHECK(recorder.count(event_type::throws_up) >= 1);
    }
}

/// The small bindings the Lua port relies on, called from Lua on real game objects:
/// rng helpers, map helpers, the memorial log, the item's color tag, and running a named
/// use action (PURIFIER) on an item that doesn't have it, which rejects a params table
/// without a user before it runs. Also calls the C++ prompt bindings (query_yn, popup).
TEST_CASE("mycus_port_lua_bindings", "[lua][mycus]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    auto& you = reset_avatar();
    event_recorder recorder;
    g->memorial().clear();
    const auto center = you.bub_pos();
    get_map().ter_set(center + point_east, ter_id("t_wall"));

    auto lua = make_lua_state();
    lua["you"] = &you;
    const auto result = lua.safe_script(R"(
        assert( gapi.one_in( 1 ) and gapi.one_in( 0 ) )
        assert( gapi.x_in_y( 2, 1 ) )
        local here = gapi.get_map()
        local center = you:bub_pos()
        local points = here:closest_points_first( center, 1 )
        assert( #points == 9 )
        assert( points[1]:rl_dist( center ) == 0 )
        passable_center = here:passable( center )
        all_neighbors_passable = true
        for i = 2, 9 do
            all_neighbors_passable = all_neighbors_passable and here:passable( points[i] )
        end
        gapi.add_memorial_entry( "Tested the memorial (m).", "Tested the memorial (f)." )
        local berry = gapi.create_item( ItypeId.new( "marloss_berry" ), 1 )
        color_tag = berry:color_in_inventory_tag()
        purifier_charges = gapi.call_iuse( "PURIFIER", { user = you, item = berry, pos = center } )
        unknown_ok, unknown_err = pcall( gapi.call_iuse, "NOT_A_USE_ACTION", { user = you, item = berry, pos = center } )
        missing_ok, missing_err = pcall( gapi.call_iuse, "PURIFIER", { item = berry, pos = center } )
        query_answer = gapi.query_yn( "Test question?" )
        gapi.popup( "Test popup." )
        for _, p in ipairs( points ) do
            if p:rl_dist( center ) == 1 and here:passable( p ) then here:marlossify( p ) end
        end
    )");
    REQUIRE(result.valid());
    CHECK(lua.get<bool>("passable_center"));
    CHECK_FALSE(lua.get<bool>("all_neighbors_passable"));
    CHECK(g->memorial().dump().find("Tested the memorial") != std::string::npos);
    CHECK(lua.get<std::string>("color_tag")
          == get_tag_from_color(item::spawn_temporary("marloss_berry")->color_in_inventory()));
    CHECK(lua.get<int>("purifier_charges") == 1);
    CHECK(recorder.count(event_type::administers_mutagen) == 1);
    CHECK_FALSE(lua.get<bool>("unknown_ok"));
    CHECK(lua.get<std::string>("unknown_err").find("unknown use action 'NOT_A_USE_ACTION'")
          != std::string::npos);
    CHECK_FALSE(lua.get<bool>("missing_ok"));
    CHECK(lua.get<std::string>("missing_err").find("'user'") != std::string::npos);
    // Prompts answer "no" in test mode; this checks the bindings exist and return.
    CHECK_FALSE(lua.get<bool>("query_answer"));
    const auto fungal =
        std::ranges::count_if(get_map().points_in_radius(center, 1), [](const auto& p) {
            return get_map().has_flag_ter("FUNGUS", p) || get_map().ter(p) == ter_id("t_marloss");
        });
    CHECK(fungal > 0);
}

/// Fungal plant examine actions: the fungal flower crumbles into spores, Marloss bushes
/// and trees give mycus fruit to a THRESH_MARLOSS character (or Marloss berries to others
/// when auto-foraging), and declining to pick a Marloss flower leaves it in place.
TEST_CASE("fungal_plant_examine_actions", "[marloss][mycus][examine]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    auto& you = reset_avatar();
    auto& here = get_map();
    const auto pos = you.bub_pos() + point_east;
    const auto count_at_feet = [&](const std::string& id) {
        auto total = 0;
        for (const auto* it : here.i_at(you.bub_pos())) {
            total += it->typeId() == itype_id(id) ? it->count() : 0;
        }
        return total;
    };

    SECTION("fungal flower crumbles into spores") {
        here.furn_set(pos, furn_str_id("f_flower_fungal").id());
        you.set_moves(100);
        here.examine(you, pos);
        CHECK(here.furn(pos) == f_null);
        CHECK(you.get_moves() == 50);
    }
    SECTION("marloss bush gives the marloss threshold a fruit") {
        here.ter_set(pos, ter_id("t_marloss"));
        you.set_mutation(trait_THRESH_MARLOSS);
        here.examine(you, pos);
        CHECK(here.ter(pos) == ter_id("t_fungus"));
        CHECK(count_at_feet("mycus_fruit") == 1);
    }
    SECTION("marloss tree gives the marloss threshold a fruit") {
        here.ter_set(pos, ter_id("t_marloss_tree"));
        you.set_mutation(trait_THRESH_MARLOSS);
        here.examine(you, pos);
        CHECK(here.ter(pos) == ter_id("t_tree_fungal"));
        CHECK(count_at_feet("mycus_fruit") == 1);
    }
    SECTION("auto-foraging a marloss bush picks berries") {
        const auto features = override_option("AUTO_FEATURES", "true");
        const auto foraging = override_option("AUTO_FORAGING", "both");
        here.ter_set(pos, ter_id("t_marloss"));
        here.examine(you, pos);
        CHECK(here.ter(pos) == ter_id("t_shrub_fungal"));
        CHECK(count_at_feet("marloss_berry") >= 2);
    }
    SECTION("declining to pick a marloss flower leaves it") {
        here.furn_set(pos, furn_str_id("f_flower_marloss").id());
        here.examine(you, pos);
        CHECK(here.furn(pos) == furn_str_id("f_flower_marloss").id());
        CHECK(count_at_feet("marloss_seed") == 0);
    }
}

/// Harvesting a grown fungal or Marloss seed: both crumble into spores and clear the
/// tile's items; the Marloss seed then grows something chosen by the harvester's
/// Mycus traits (a Marloss bush for a hungry M_DEPENDENT, a fungal blossom for
/// M_DEFENDER, a Marloss flower for THRESH_MYCUS).
TEST_CASE("fungal_seed_harvest", "[marloss][mycus][examine]") {
    clear_all_state();
    build_test_map(ter_id("t_dirt"));
    auto& you = reset_avatar();
    auto& here = get_map();
    const auto pos = you.bub_pos() + point_east;
    const auto plant = [&](const std::string& seed) {
        here.furn_set(pos, furn_str_id("f_plant_harvest").id());
        here.add_item(pos, item::spawn(itype_id(seed), calendar::turn));
    };

    SECTION("fungal seeds") {
        plant("fungal_seeds");
        iexamine::harvest_plant(you, pos, false);
        CHECK(here.furn(pos) == f_null);
        CHECK(here.i_at(pos).empty());
    }
    SECTION("marloss seed for a hungry mycus dependent") {
        you.set_mutation(trait_THRESH_MYCUS);
        you.set_mutation(trait_M_DEPENDENT);
        plant("marloss_seed");
        iexamine::harvest_plant(you, pos, false);
        CHECK(here.ter(pos) == ter_id("t_marloss"));
        CHECK(here.furn(pos) == f_null);
        CHECK(here.i_at(pos).empty());
    }
    SECTION("marloss seed for a defender") {
        you.set_mutation(trait_id("M_DEFENDER"));
        plant("marloss_seed");
        iexamine::harvest_plant(you, pos, false);
        const auto* blossom = g->critter_at<monster>(pos);
        REQUIRE(blossom != nullptr);
        CHECK(blossom->type->id == mtype_id("mon_fungal_blossom"));
    }
    SECTION("marloss seed for the mycus") {
        you.set_mutation(trait_THRESH_MYCUS);
        plant("marloss_seed");
        iexamine::harvest_plant(you, pos, false);
        CHECK(here.furn(pos) == furn_str_id("f_flower_marloss").id());
    }
}

/// M_FERTILE, M_BLOOM and M_PROVENANCE are one-shot actives: using one spreads spores
/// or blossoms and switches the mutation off again.
TEST_CASE("mycus_active_mutations_switch_off", "[mycus][mutations]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    for (const auto* id : {"M_FERTILE", "M_BLOOM", "M_PROVENANCE"}) {
        CAPTURE(id);
        auto& you = reset_avatar();
        you.set_mutation(trait_THRESH_MYCUS);
        you.set_mutation(trait_id(id));
        you.set_stored_kcal(you.max_stored_kcal());
        you.activate_mutation(trait_id(id));
        CHECK(you.has_trait(trait_id(id)));
        CHECK_FALSE(you.has_active_mutation(trait_id(id)));
    }
}

/// Fungal infection: the Mycus vomits it out at once; otherwise the first stage turns
/// into the second after an hour.
TEST_CASE("fungus_effect_progression", "[mycus][effect]") {
    clear_all_state();
    build_test_map(ter_id("t_grass"));
    event_recorder recorder;

    SECTION("the mycus purges the infection") {
        auto& you = reset_avatar();
        you.set_mutation(trait_THRESH_MYCUS);
        you.add_effect(effect_fungus, 1_turns, bodypart_str_id::NULL_ID());
        you.process_effects();
        you.process_effects();
        CHECK_FALSE(you.has_effect(effect_fungus));
        CHECK(recorder.count(event_type::throws_up) == 1);
    }
    SECTION("first stage worsens after an hour") {
        auto& you = reset_avatar();
        you.add_effect(effect_fungus, 1_turns, bodypart_str_id::NULL_ID());
        you.get_effect(effect_fungus).set_duration(2_hours);
        REQUIRE(you.get_effect(effect_fungus).get_intensity() == 1);
        you.process_effects();
        CHECK(you.get_effect(effect_fungus).get_intensity() == 2);
    }
}
