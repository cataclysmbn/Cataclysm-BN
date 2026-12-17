#include "avatar.h"
#include "bionics.h"
#include "calendar.h"
#include "catch/catch.hpp"
#include "examine_item_menu.h"
#include "input.h"
#include "item.h"
#include "itype.h"
#include "json.h"
#include "npc.h"
#include "pimpl.h"
#include "player.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "type_id.h"
#include "units.h"

#include <climits>
#include <list>
#include <memory>
#include <sstream>
#include <string>

static void clear_bionics(player& p) {
    p.my_bionics->clear();
    p.set_power_level(0_kJ);
    p.set_max_power_level(0_kJ);
}

static void test_consumable_charges(
    player& p, std::string& itemname, bool when_none, bool when_max) {
    item& it = *item::spawn_temporary(itemname, calendar::start_of_cataclysm, 0);

    INFO("\'" + it.tname() + "\' is count-by-charges");
    CHECK(it.count_by_charges());

    it.charges = 0;
    INFO("consume \'" + it.tname() + "\' with " + std::to_string(it.charges) + " charges");
    REQUIRE(p.can_consume(it) == when_none);

    it.charges = INT_MAX;
    INFO("consume \'" + it.tname() + "\' with " + std::to_string(it.charges) + " charges");
    REQUIRE(p.can_consume(it) == when_max);
}

static void test_consumable_ammo(
    player& p, std::string& itemname, bool when_empty, bool when_full) {
    detached_ptr<item> it = item::spawn(itemname, calendar::start_of_cataclysm, 0);

    it->ammo_unset();
    INFO("consume \'" + it->tname() + "\' with " + std::to_string(it->ammo_remaining())
         + " charges");
    REQUIRE(p.can_consume(*it) == when_empty);

    it->ammo_set(it->ammo_default(), -1); // -1 -> full
    INFO("consume \'" + it->tname() + "\' with " + std::to_string(it->ammo_remaining())
         + " charges");
    REQUIRE(p.can_consume(*it) == when_full);
}

TEST_CASE("bionics", "[bionics] [item]") {
    clear_all_state();
    avatar& dummy = get_avatar();
    // one section failing shouldn't affect the rest
    clear_bionics(dummy);

    // Could be a SECTION, but prerequisite for many tests.
    INFO("no power capacity at first");
    CHECK(!dummy.has_max_power());

    dummy.add_bionic(bionic_id("bio_power_storage"));

    INFO("adding Power Storage CBM only increases capacity");
    CHECK(!dummy.has_power());
    REQUIRE(dummy.has_max_power());

    SECTION("bio_batteries") {
        give_and_activate_bionic(dummy, bionic_id("bio_batteries"));

        static const std::list<std::string> always = {
            "battery" // old-school
        };
        for (auto it : always) { test_consumable_charges(dummy, it, true, true); }
        CHECK(examine_item_menu::rate_action_eat(
                  dummy, *item::spawn_temporary("battery", calendar::start_of_cataclysm, 100))
              == examine_item_menu::hint_rating::good);
        auto cell = item::spawn("light_battery_cell");
        cell->ammo_set(cell->ammo_default(), -1);
        CHECK(examine_item_menu::rate_action_eat(dummy, *cell)
              == examine_item_menu::hint_rating::good);
        dummy.set_value(
            "battery", std::to_string(dummy.get_total_fuel_capacity(itype_id("battery"))));
        CHECK(examine_item_menu::rate_action_eat(
                  dummy, *item::spawn_temporary("battery", calendar::start_of_cataclysm, 100))
              == examine_item_menu::hint_rating::cant);

        static const std::list<std::string> never = {
            "flashlight",  // !is_magazine()
            "laser_rifle", // NO_UNLOAD, uses ups_charges
            "UPS_off",     // NO_UNLOAD, !is_magazine()
            "battery_car"  // NO_UNLOAD, is_magazine()
        };
        for (auto it : never) { test_consumable_ammo(dummy, it, false, false); }
    }

    SECTION("bio_furnace") {
        give_and_activate_bionic(dummy, bionic_id("bio_furnace"));
        const auto& rag = *item::spawn_temporary("rag");
        REQUIRE(dummy.get_cbm_rechargeable_with(rag) == rechargeable_cbm::furnace);

        CHECK(
            examine_item_menu::rate_action_eat(dummy, rag) == examine_item_menu::hint_rating::good);
        dummy.set_power_level(dummy.get_max_power_level());
        CHECK(
            examine_item_menu::rate_action_eat(dummy, rag) == examine_item_menu::hint_rating::iffy);
    }

    // TODO: bio_cable
    // TODO: (pick from stuff with power_source)
}

static const bionic_id bio_reactor("bio_reactor");
static const bionic_id bio_advreactor("bio_advreactor");
static const auto bio_reactoroverride = bionic_id("bio_reactoroverride");
static const itype_id itype_plut_cell("plut_cell");
static const auto malformed_fuel_stock = std::string("not-a-number");

/// Helper: set up a character with power storage and a reactor bionic loaded with fuel.
/// Returns a reference to the installed bionic.
static auto setup_reactor(player& p, const bionic_id& reactor_id, int fuel_stock) -> bionic& {
    clear_bionics(p);
    p.add_bionic(bionic_id("bio_power_storage"));
    p.set_max_power_level(100_kJ);
    p.set_power_level(0_kJ);
    p.add_bionic(reactor_id);
    // Always reset fuel state to avoid leaking values between test sections.
    if (fuel_stock > 0) {
        p.set_value(itype_plut_cell.str(), std::to_string(fuel_stock));
    } else {
        p.remove_value(itype_plut_cell.str());
    }
    return p.get_bionic_state(reactor_id);
}

TEST_CASE("microreactor_fuel_consumption", "[bionics] [reactor]") {
    clear_all_state();
    auto& dummy = get_avatar();

    SECTION("bio_reactor consumes plutonium when active") {
        auto initial_fuel = 100;
        auto& bio = setup_reactor(dummy, bio_reactor, initial_fuel);

        // Activate with plut_cell fuel available
        REQUIRE(dummy.activate_bionic(bio));
        REQUIRE(bio.powered);

        // Drain the charge_timer so burn_fuel fires next process
        bio.charge_timer = 0;
        dummy.process_bionic(bio);

        auto remaining = std::stoi(dummy.get_value(itype_plut_cell.str()));
        CHECK(remaining < initial_fuel);
    }

    SECTION("bio_advreactor consumes plutonium when active") {
        auto initial_fuel = 100;
        auto& bio = setup_reactor(dummy, bio_advreactor, initial_fuel);

        REQUIRE(dummy.activate_bionic(bio));
        REQUIRE(bio.powered);

        bio.charge_timer = 0;
        dummy.process_bionic(bio);

        auto remaining = std::stoi(dummy.get_value(itype_plut_cell.str()));
        CHECK(remaining < initial_fuel);
    }

    SECTION("bio_reactor cannot activate without plutonium") {
        auto& bio = setup_reactor(dummy, bio_reactor, 0);

        CHECK_FALSE(dummy.activate_bionic(bio));
        CHECK_FALSE(bio.powered);
    }

    SECTION("bio_reactor generates passive power when inactive") {
        auto& bio = setup_reactor(dummy, bio_reactor, 0);

        REQUIRE_FALSE(bio.powered);

        auto power_before = dummy.get_power_level();
        dummy.process_bionic(bio);
        auto power_after = dummy.get_power_level();

        CHECK(power_after > power_before);
    }

    SECTION("bio_reactor active power exceeds passive power") {
        // When active with fuel, a reactor should generate significantly more power
        // than the passive generation from the perpetual atomic battery fuel.
        auto& bio = setup_reactor(dummy, bio_reactor, 1000);

        // Measure passive power (bionic off)
        REQUIRE_FALSE(bio.powered);
        auto power_before_passive = dummy.get_power_level();
        dummy.process_bionic(bio);
        auto passive_gain = dummy.get_power_level() - power_before_passive;
        REQUIRE(passive_gain > 0_kJ);

        // Now activate and measure active power
        dummy.set_power_level(0_kJ);
        REQUIRE(dummy.activate_bionic(bio));
        bio.charge_timer = 0;
        auto power_before_active = dummy.get_power_level();
        dummy.process_bionic(bio);
        auto active_gain = dummy.get_power_level() - power_before_active;

        CHECK(active_gain > passive_gain);
    }

    SECTION("bio_reactoroverride without plutonium powers down instead of throwing") {
        setup_reactor(dummy, bio_reactor, 0);
        REQUIRE(dummy.has_bionic(bio_reactoroverride));
        auto& safety_override = dummy.get_bionic_state(bio_reactoroverride);

        dummy.set_power_level(safety_override.info().power_activate);
        REQUIRE(dummy.activate_bionic(safety_override));
        REQUIRE(safety_override.powered);

        CHECK_NOTHROW(dummy.process_turn());
        CHECK_NOTHROW(dummy.process_items());
        CHECK_FALSE(safety_override.powered);
    }

    SECTION("bio_reactoroverride produces extra power and radiation while reactor runs") {
        auto& reactor = setup_reactor(dummy, bio_reactor, 1000);
        REQUIRE(dummy.has_bionic(bio_reactoroverride));
        auto& safety_override = dummy.get_bionic_state(bio_reactoroverride);

        REQUIRE(dummy.activate_bionic(reactor));
        dummy.set_power_level(safety_override.info().power_activate);
        REQUIRE(dummy.activate_bionic(safety_override));
        REQUIRE(safety_override.powered);

        const auto power_before = dummy.get_power_level();
        const auto rad_before = dummy.get_rad();
        dummy.process_turn();
        dummy.process_items();

        CHECK(safety_override.powered);
        CHECK(dummy.get_power_level() > power_before);
        CHECK(dummy.get_rad() > rad_before);
    }

    SECTION("bio_reactor with malformed plutonium powers down instead of throwing") {
        auto& reactor = setup_reactor(dummy, bio_reactor, 0);
        dummy.set_value(itype_plut_cell.str(), malformed_fuel_stock);

        REQUIRE(dummy.activate_bionic(reactor));
        REQUIRE(reactor.powered);
        reactor.charge_timer = 0;

        CHECK_NOTHROW(dummy.process_turn());
        CHECK_NOTHROW(dummy.process_items());
        CHECK_FALSE(reactor.powered);
    }

    SECTION("bio_reactoroverride with malformed plutonium powers down instead of throwing") {
        setup_reactor(dummy, bio_reactor, 0);
        dummy.set_value(itype_plut_cell.str(), malformed_fuel_stock);
        auto& safety_override = dummy.get_bionic_state(bio_reactoroverride);

        dummy.set_power_level(safety_override.info().power_activate);
        REQUIRE(dummy.activate_bionic(safety_override));
        REQUIRE(safety_override.powered);

        CHECK_NOTHROW(dummy.process_turn());
        CHECK_NOTHROW(dummy.process_items());
        CHECK_FALSE(safety_override.powered);
    }

    SECTION("bionic fuel storage helpers treat malformed fuel as empty") {
        setup_reactor(dummy, bio_reactor, 0);
        dummy.set_value(itype_plut_cell.str(), malformed_fuel_stock);

        CHECK_NOTHROW(dummy.get_fuel_type_available(itype_plut_cell));
        CHECK(dummy.get_fuel_type_available(itype_plut_cell) == 0);
        CHECK_NOTHROW(dummy.get_fuel_capacity(itype_plut_cell));
        CHECK_NOTHROW(dummy.update_fuel_storage(itype_plut_cell));
    }
}

TEST_CASE("microreactor_installation_paths", "[bionics][reactor]") {
    clear_all_state();
    auto& dummy = get_avatar();

    SECTION("bio_reactor does not require upgraded_bionic for direct install") {
        clear_bionics(dummy);

        // Create a bio_reactor CBM item
        auto cbm = item::spawn_temporary("bio_reactor", calendar::turn_zero);
        const auto& bid = cbm->type->bionic->id.obj();

        // Verify bio_reactor does NOT have upgraded_bionic set
        // (this allows direct installation without requiring bio_atomic_battery)
        CHECK_FALSE(bid.upgraded_bionic);
    }

    SECTION("bio_reactor can be installed directly") {
        clear_bionics(dummy);
        REQUIRE_FALSE(dummy.has_bionic(bionic_id("bio_atomic_battery")));

        // Directly install microreactor using add_bionic
        dummy.add_bionic(bio_reactor);
        CHECK(dummy.has_bionic(bio_reactor));
    }
}

TEST_CASE("bionic_uninstall_removes_its_power_capacity_once", "[bionics]") {
    clear_all_state();
    player& dummy = get_avatar();
    clear_bionics(dummy);
    const auto small_storage = bionic_id("bio_power_storage");
    dummy.add_bionic(small_storage);
    dummy.add_bionic(bionic_id("bio_power_storage_mkII"));
    REQUIRE(dummy.get_max_power_level() == 350_kJ);

    dummy.perform_uninstall(small_storage, 0, 100, 10);

    CHECK(dummy.get_max_power_level() == 250_kJ);
}

TEST_CASE("npc_with_negative_bionic_power_loads_with_zero_power", "[bionics][npc]") {
    clear_all_state();
    npc saved;
    saved.set_max_power_level(-2_kJ);
    saved.set_power_level(-2_kJ);
    std::ostringstream out;
    JsonOut jsout(out);
    saved.serialize(jsout);

    std::istringstream in(out.str());
    JsonIn jsin(in);
    npc loaded;
    REQUIRE_NOTHROW(loaded.deserialize(jsin));
    CHECK(loaded.get_power_level() == 0_J);
    CHECK(loaded.get_max_power_level() == 0_J);
}

/// Checks the confirmation prompt for a CBM install with 100% success.
/// The DEBUG_BIONICS trait sets the success chance to 100%. In tests, every prompt gets "no".
/// can_install_bionics must return true for an autodoc install of a test CBM, because
/// the player already picked the CBM in the autodoc menu. A self-install keeps the prompt, so the
/// result is false.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/6282
TEST_CASE("skips_confirmation_for_flawless_autodoc_install", "[bionics]") {
    clear_all_state();
    auto& you = get_avatar();
    clear_bionics(you);
    you.set_mutation(trait_id("DEBUG_BIONICS"));
    const auto& cbm = *item::spawn_temporary("test_bionic")->type;

    CHECK(you.can_install_bionics(cbm, you, true));
    CHECK_FALSE(you.can_install_bionics(cbm, you, false));
}

/// Checks that a new bionic does not get a letter that the bionic menu uses as a key.
/// In the bionic menu, `q` closes the menu and `s` opens the sort menu.
/// So the player cannot pick a bionic on these letters.
/// Fill letters `a` to `p`: the free letter is `r`. Then also fill `r`: the free letter is `t`.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/1843
TEST_CASE("free_bionic_letter_skips_bionic_menu_keys", "[bionics]") {
    inp_mngr.init();
    auto bionics = bionic_collection();
    for (auto letter = 'a'; letter < 'q'; ++letter) {
        bionics.emplace_back(bionic_id("bio_flashlight"), letter);
    }
    CHECK(get_free_invlet(bionics) == 'r');

    bionics.emplace_back(bionic_id("bio_flashlight"), 'r');
    CHECK(get_free_invlet(bionics) == 't');
}
