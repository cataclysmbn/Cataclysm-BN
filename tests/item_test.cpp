#include "avatar.h"
#include "calendar.h"
#include "catalua/catalua_impl.h"
#include "catalua_sol.h"
#include "catch/catch.hpp"
#include "enums.h"
#include "flag.h"
#include "item.h"
#include "item/ammo_effect.h"
#include "itype.h"
#include "map/field_type.h"
#include "math_defines.h"
#include "player_helpers.h"
#include "ret_val.h"
#include "type_id.h"
#include "units.h"
#include "utils/cached_item_options.h"
#include "value_ptr.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <type_traits>

static_assert(std::is_same_v<units::volume::value_type, std::int64_t>);

TEST_CASE("containers_do_not_mix_liquids_and_solids", "[item][container][liquid]") {
    auto container = item::spawn("test_jug_plastic");
    const auto& liquid = *item::spawn_temporary("test_item_group_water");
    const auto& solid = *item::spawn_temporary("test_rock");
    const auto& single_solid = *item::spawn_temporary("test_amputator");

    REQUIRE(liquid.made_of(LIQUID));
    REQUIRE(solid.made_of(SOLID));
    REQUIRE(solid.count_by_charges());
    REQUIRE_FALSE(single_solid.count_by_charges());

    SECTION("empty containers accept either kind") {
        CHECK(container->can_contain(liquid));
        CHECK(container->can_contain(solid));
        CHECK(container->get_remaining_capacity_for_liquid(liquid) > 0);
        CHECK(container->get_remaining_capacity_for_liquid(solid) > 0);
        CHECK(container->is_reloadable_with(liquid.typeId()));
        CHECK(container->is_reloadable_with(solid.typeId()));
    }

    SECTION("solids prevent adding liquids") {
        container->put_in(item::spawn(solid.typeId(), calendar::turn, 1));
        CHECK_FALSE(container->can_contain(liquid));
        CHECK_FALSE(container->can_contain(*liquid.type));
        CHECK(container->get_remaining_capacity_for_liquid(liquid) == 0);
        CHECK_FALSE(container->can_reload_with(liquid.typeId()));
        CHECK_FALSE(container->is_reloadable_with(liquid.typeId()));
        auto rejected = container->fill_with(item::spawn(liquid.typeId(), calendar::turn, 1));
        REQUIRE(rejected);
        CHECK(rejected->charges == 1);
        CHECK(container->contents.num_item_stacks() == 1);
        CHECK(container->can_contain(single_solid));
        CHECK(container->is_reloadable_with(single_solid.typeId()));
    }

    SECTION("liquids prevent adding both kinds of solids") {
        container->put_in(item::spawn(liquid.typeId(), calendar::turn, 1));
        CHECK_FALSE(container->can_contain(solid));
        CHECK_FALSE(container->can_contain(*single_solid.type));
        CHECK(container->get_remaining_capacity_for_liquid(solid) == 0);
        CHECK_FALSE(container->can_reload_with(solid.typeId()));
        CHECK_FALSE(container->is_reloadable_with(single_solid.typeId()));
        auto rejected = container->fill_with(item::spawn(solid.typeId(), calendar::turn, 1));
        REQUIRE(rejected);
        CHECK(rejected->charges == 1);
        CHECK(container->contents.num_item_stacks() == 1);
        CHECK(container->can_contain(liquid));
        CHECK(container->get_remaining_capacity_for_liquid(liquid) > 0);
        CHECK(container->is_reloadable_with(liquid.typeId()));
    }

    SECTION("emptying the container allows changing kinds") {
        container->put_in(item::spawn(solid.typeId(), calendar::turn, 1));
        container->contents.clear_items();
        CHECK(container->get_remaining_capacity_for_liquid(liquid) > 0);
        container->put_in(item::spawn(liquid.typeId(), calendar::turn, 1));
        container->contents.clear_items();
        CHECK(container->can_contain(single_solid));
        CHECK(container->is_reloadable_with(single_solid.typeId()));
    }
}

TEST_CASE("item_volume", "[item]") {
    // Need to pick some item here which is count_by_charges and for which each
    // charge is at least 1_ml.  Battery works for now.
    item& i = *item::spawn_temporary(
        "battery", calendar::start_of_cataclysm, item::default_charges_tag());
    REQUIRE(i.count_by_charges());
    // Would be better with Catch2 generators
    const units::volume big_volume = units::from_milliliter(std::numeric_limits<int>::max() / 2);
    for (units::volume v : {0_ml, 1_ml, i.volume(), big_volume}) {
        INFO("checking batteries that fit in " << v);
        const int charges_that_should_fit = i.charges_per_volume(v);
        i.charges = charges_that_should_fit;
        CHECK(i.volume() <= v); // this many charges should fit
        i.charges++;
        CHECK(i.volume() > v); // one more charge should not fit
    }
}

TEST_CASE("solitary_item_has_no_charges", "[item]") {
    const item& grenade =
        *item::spawn_temporary("grenade", calendar::start_of_cataclysm, item::solitary_tag());

    REQUIRE_FALSE(grenade.count_by_charges());
    CHECK(grenade.charges == 0);
}

TEST_CASE("large_item_storage_volumes", "[item][volume]") {
    constexpr auto legacy_int_limit_ml = static_cast<std::int64_t>(std::numeric_limits<int>::max());
    const auto volume_above_legacy_int_limit = units::from_milliliter(legacy_int_limit_ml + 1);
    CHECK(units::to_milliliter(volume_above_legacy_int_limit) == legacy_int_limit_ml + 1);

    const item& large_container = *item::spawn_temporary("test_large_container");
    CHECK(large_container.get_container_capacity() == 3000000_liter);
}

TEST_CASE("nested_containers_account_for_their_internal_capacity", "[item][volume][container]") {
    auto inner_box = item::spawn("box_large", calendar::start_of_cataclysm);
    auto middle_box = item::spawn("box_large", calendar::start_of_cataclysm);
    auto outer_box = item::spawn("box_large", calendar::start_of_cataclysm);

    REQUIRE(inner_box->volume() == 3_liter);
    REQUIRE(inner_box->get_container_capacity() == 5_liter);
    middle_box->put_in(std::move(inner_box));
    outer_box->put_in(std::move(middle_box));

    CHECK(outer_box->contents.item_size_modifier() == 5_liter);
    CHECK(outer_box->contents.front().contents.item_size_modifier() == 5_liter);
    CHECK(outer_box->contents.front().volume() == 3_liter);
    CHECK(outer_box->contents.front().get_container_capacity() == 5_liter);

    const auto backpack = item::spawn("backpack", calendar::start_of_cataclysm);
    CHECK(backpack->volume() == 2_liter);
    CHECK(backpack->get_total_capacity() == 15_liter);
    CHECK(backpack->volume_for_storage() == 15_liter);
}

TEST_CASE("charge_volume_calculation_uses_wide_intermediate", "[item][volume]") {
    item& battery = *item::spawn_temporary(
        "battery", calendar::start_of_cataclysm, item::default_charges_tag());
    REQUIRE(battery.count_by_charges());

    const auto volume_with_int_overflowing_product = units::from_milliliter(
        static_cast<std::int64_t>(std::numeric_limits<int>::max()) / 2 + 1);
    CHECK(battery.charges_per_volume(volume_with_int_overflowing_product)
          == units::to_milliliter(volume_with_int_overflowing_product));
    CHECK(battery.charges_per_volume(units::volume_max) == item::INFINITE_CHARGES);
    CHECK(battery.type->charges_per_volume(units::volume_max) == item::INFINITE_CHARGES);
}

TEST_CASE("simple_item_layers", "[item]") {
    CHECK(item::spawn_temporary("arm_warmers")->get_layer() == UNDERWEAR_LAYER);
    CHECK(item::spawn_temporary("10gal_hat")->get_layer() == REGULAR_LAYER);
    CHECK(item::spawn_temporary("baldric")->get_layer() == WAIST_LAYER);
    CHECK(item::spawn_temporary("aep_suit")->get_layer() == OUTER_LAYER);
    CHECK(item::spawn_temporary("2byarm_guard")->get_layer() == BELTED_LAYER);
}

TEST_CASE("gun_layer", "[item]") {
    item& gun = *item::spawn_temporary("win70");
    detached_ptr<item> mod = item::spawn("shoulder_strap");
    CHECK(gun.is_gunmod_compatible(*mod).success());
    gun.put_in(std::move(mod));
    CHECK(gun.get_layer() == BELTED_LAYER);
}

TEST_CASE("ethereal_item_with_malformed_counter_expires_without_throwing", "[item]") {
    auto ethereal = item::spawn("rock");
    ethereal->set_flag(flag_ETHEREAL_ITEM);
    ethereal->set_var("ethereal", "not-a-number");

    CHECK_NOTHROW(
        ethereal = item::process(std::move(ethereal), nullptr, tripoint_bub_ms::zero(), false, 1));
    CHECK_FALSE(ethereal);
}

/// Checks the "ethereal" countdown of an item when Lua sets the counter with set_var_num.
/// This is the call in the E-Ink tablet mod. The player saw -1 turns on a loaded e-book, and the
/// e-book disappeared at once.
/// Set "ethereal" to 601 from Lua and process the item for 1 turn.
/// Expected: the item stays, and its "ethereal" counter is 600.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/10015
TEST_CASE("counts_down_ethereal_counter_set_from_lua_number", "[item][lua]") {
    auto ethereal = item::spawn("rock");
    ethereal->set_flag(flag_ETHEREAL_ITEM);
    auto lua = make_lua_state();
    lua["test_item"] = &*ethereal;
    REQUIRE(lua.safe_script(R"(test_item:set_var_num("ethereal", 601))").valid());

    ethereal = item::process(std::move(ethereal), nullptr, tripoint_bub_ms::zero(), false, 1);
    REQUIRE(ethereal);
    CHECK(ethereal->get_var("ethereal", 0) == 600);
}

/// Checks the name of an ethereal item whose "ethereal" var was stored from a double, as Lua
/// set_var_num does for a book printed from the e-ink tablet (ebook_lua mod).
/// The var is "3601.000000000000000". The name must show "(3601 turns)".
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/10759
TEST_CASE("ethereal_item_with_double_counter_shows_whole_turns", "[item]") {
    auto ethereal = item::spawn("rock");
    ethereal->set_flag(flag_ETHEREAL_ITEM);
    ethereal->set_var("ethereal", 3601.0);
    CAPTURE(ethereal->get_var("ethereal"));
    CHECK(ethereal->tname().contains("(3601 turns)"));
}

TEST_CASE("gun_cycle_mode_wraps_from_last_to_first", "[item]") {
    item& reach_bow = *item::spawn_temporary("reach_bow");
    const auto modes = reach_bow.gun_all_modes();

    REQUIRE(modes.size() >= 2);

    const auto first_mode = modes.begin()->first;
    const auto second_mode = std::next(modes.begin())->first;
    const auto last_mode = std::prev(modes.end())->first;

    REQUIRE(reach_bow.gun_set_mode(first_mode));
    reach_bow.gun_cycle_mode();
    CHECK(reach_bow.gun_get_mode_id() == second_mode);

    REQUIRE(reach_bow.gun_set_mode(last_mode));
    reach_bow.gun_cycle_mode();
    CHECK(reach_bow.gun_get_mode_id() == first_mode);
}

TEST_CASE("common_liquids_define_spill_fields", "[item][liquid][field]") {
    CHECK(item::spawn_temporary("water")->type->spill_field == field_type_id("fd_water"));
    CHECK(item::spawn_temporary("salt_water")->type->spill_field == field_type_id("fd_salt_water"));
    CHECK(
        item::spawn_temporary("soapy_water")->type->spill_field == field_type_id("fd_soapy_water"));
    CHECK(item::spawn_temporary("water_sewage")->type->spill_field == field_type_id("fd_sewage"));
    CHECK(item::spawn_temporary("gasoline")->type->spill_field == field_type_id("fd_fuel"));
    CHECK(item::spawn_temporary("motor_oil")->type->spill_field == field_type_id("fd_oil"));
    CHECK(item::spawn_temporary("plut_slurry")->type->spill_field
          == field_type_id("fd_plutonium_slurry"));
    CHECK(field_type_id("fd_water").obj().get_tint() == c_cyan);
    CHECK(field_type_id("fd_water").obj().get_tint_rgb() == RGBColor::try_parse("cyan"));
    CHECK(field_type_id("fd_sewage").obj().get_tint() == c_brown);
    CHECK(field_type_id("test_fd_rgb_tint").obj().get_tint() == c_unset);
    CHECK(field_type_id("test_fd_rgb_tint").obj().get_tint_rgb() == RGBColor::try_parse("#123456"));
    CHECK(item::spawn_temporary("soapy_water")->ammo_type() == ammotype("water"));
    CHECK(field_type_id("fd_soapy_water").obj().get_intensity_level().field_effects.size() == 1);
    CHECK(field_type_id("fd_soapy_water").obj().get_intensity_level().field_effects.front().id
          == efftype_id("downed"));
    CHECK(field_type_id("fd_plutonium_slurry").obj().get_extra_radiation_max(0) == 0);
    CHECK(field_type_id("fd_plutonium_slurry").obj().get_extra_radiation_max(1) == 0);
    CHECK(field_type_id("fd_plutonium_slurry").obj().get_extra_radiation_max(2) == 1);
}

TEST_CASE("field_tints_follow_json_inheritance", "[field][fluid_regression]") {
    const auto& rgb = field_type_id("test_fd_rgb_tint").obj();
    const auto& inherited_rgb = field_type_id("test_fd_rgb_tint_inherited").obj();
    REQUIRE(rgb.get_tint_rgb() == RGBColor::try_parse("#123456"));
    CHECK(inherited_rgb.get_tint_rgb() == rgb.get_tint_rgb());
    CHECK(inherited_rgb.get_tint() == rgb.get_tint());

    const auto& palette = field_type_id("test_fd_palette_tint").obj();
    const auto& inherited_palette = field_type_id("test_fd_palette_tint_inherited").obj();
    REQUIRE(palette.get_tint() == c_red);
    CHECK(palette.get_tint_rgb() == RGBColor::try_parse("red"));
    CHECK(inherited_palette.get_tint() == palette.get_tint());
    CHECK(inherited_palette.get_tint_rgb() == palette.get_tint_rgb());
    CHECK_FALSE(field_type_id("test_fd_nonflammable").obj().get_tint_rgb().has_value());
}

TEST_CASE("super_soaker_uses_water_without_mount_restrictions", "[item][gun]") {
    item& squirt_gun = *item::spawn_temporary("super_soaker");

    CHECK(squirt_gun.ammo_types().count(ammotype("water")) == 1);
    CHECK(squirt_gun.ammo_default() == itype_id("water"));
    CHECK_FALSE(squirt_gun.has_flag(flag_MOUNTED_GUN));
}

TEST_CASE("water_cannons_inherit_liquid_trail_effects_from_ammo", "[item][gun][field]") {
    item& squirt_gun = *item::spawn_temporary("super_soaker");

    squirt_gun.ammo_set(itype_id("water"), 1);
    CHECK(squirt_gun.ammo_effects().contains(ammo_effect_str_id("STREAM_WATER")));

    squirt_gun.ammo_set(itype_id("soapy_water"), 1);
    CHECK(squirt_gun.ammo_effects().contains(ammo_effect_str_id("STREAM_SOAPY_WATER")));
}

TEST_CASE("stacking_cash_cards", "[item]") {
    // Differently-charged cash cards should stack if neither is zero.
    item& cash0 = *item::spawn_temporary("cash_card", calendar::turn_zero, 0);
    item& cash1 = *item::spawn_temporary("cash_card", calendar::turn_zero, 1);
    item& cash2 = *item::spawn_temporary("cash_card", calendar::turn_zero, 2);
    CHECK(!cash0.stacks_with(cash1));
    CHECK(cash1.stacks_with(cash2));
}

// second minute hour day week season year

TEST_CASE("stacking_over_time", "[item]") {
    item& A = *item::spawn_temporary("bologna");
    item& B = *item::spawn_temporary("bologna");

    GIVEN("Two items with the same birthday (stack mode: legacy)") {
        merge_comestible_mode = merge_comestible_t::merge_legacy;

        REQUIRE(A.stacks_with(B));
        WHEN("the items are aged different numbers of seconds") {
            A.mod_rot(A.type->comestible->spoils - 1_turns);
            B.mod_rot(B.type->comestible->spoils - 3_turns);
            THEN("they don't stack") { CHECK(!A.stacks_with(B)); }
        }
        WHEN("the items are aged the same to the minute but different numbers of seconds") {
            A.mod_rot(A.type->comestible->spoils - 5_minutes);
            B.mod_rot(B.type->comestible->spoils - 5_minutes);
            B.mod_rot(-5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged a few seconds different but different minutes") {
            A.mod_rot(A.type->comestible->spoils - 5_minutes);
            B.mod_rot(B.type->comestible->spoils - 5_minutes);
            B.mod_rot(5_turns);
            THEN("they don't stack") { CHECK(!A.stacks_with(B)); }
        }
        WHEN("the items are aged the same to the hour but different numbers of minutes") {
            A.mod_rot(A.type->comestible->spoils - 5_hours);
            B.mod_rot(B.type->comestible->spoils - 5_hours);
            B.mod_rot(-5_minutes);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged a few seconds different but different hours") {
            A.mod_rot(A.type->comestible->spoils - 5_hours);
            B.mod_rot(B.type->comestible->spoils - 5_hours);
            B.mod_rot(5_turns);
            THEN("they don't stack") { CHECK(!A.stacks_with(B)); }
        }
        WHEN("the items are aged the same to the day but different numbers of seconds") {
            A.mod_rot(A.type->comestible->spoils - 3_days);
            B.mod_rot(B.type->comestible->spoils - 3_days);
            B.mod_rot(-5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged a few seconds different but different days") {
            A.mod_rot(A.type->comestible->spoils - 3_days);
            B.mod_rot(B.type->comestible->spoils - 3_days);
            B.mod_rot(5_turns);
            THEN("they don't stack") { CHECK(!A.stacks_with(B)); }
        }
        WHEN("the items are aged the same to the week but different numbers of seconds") {
            A.mod_rot(A.type->comestible->spoils - 7_days);
            B.mod_rot(B.type->comestible->spoils - 7_days);
            B.mod_rot(-5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged a few seconds different but different weeks") {
            A.mod_rot(A.type->comestible->spoils - 7_days);
            B.mod_rot(B.type->comestible->spoils - 7_days);
            B.mod_rot(5_turns);
            THEN("they don't stack") { CHECK(!A.stacks_with(B)); }
        }
        WHEN("the items are aged the same to the season but different numbers of seconds") {
            A.mod_rot(A.type->comestible->spoils - calendar::season_length());
            B.mod_rot(B.type->comestible->spoils - calendar::season_length());
            B.mod_rot(-5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged a few seconds different but different seasons") {
            A.mod_rot(A.type->comestible->spoils - calendar::season_length());
            B.mod_rot(B.type->comestible->spoils - calendar::season_length());
            B.mod_rot(5_turns);
            THEN("they don't stack") { CHECK(!A.stacks_with(B)); }
        }
    }

    GIVEN("Two items with the same birthday (stack mode: all)") {
        merge_comestible_mode = merge_comestible_t::merge_all;
        similarity_threshold = 1.0f;

        REQUIRE(A.stacks_with(B));
        WHEN("the items are aged different numbers of seconds") {
            A.mod_rot(A.type->comestible->spoils - 1_turns);
            B.mod_rot(B.type->comestible->spoils - 3_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged the same to the minute but different numbers of seconds") {
            A.mod_rot(A.type->comestible->spoils - 5_minutes);
            B.mod_rot(B.type->comestible->spoils - 5_minutes);
            B.mod_rot(-5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged a few seconds different but different minutes") {
            A.mod_rot(A.type->comestible->spoils - 5_minutes);
            B.mod_rot(B.type->comestible->spoils - 5_minutes);
            B.mod_rot(5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged the same to the hour but different numbers of minutes") {
            A.mod_rot(A.type->comestible->spoils - 5_hours);
            B.mod_rot(B.type->comestible->spoils - 5_hours);
            B.mod_rot(-5_minutes);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged a few seconds different but different hours") {
            A.mod_rot(A.type->comestible->spoils - 5_hours);
            B.mod_rot(B.type->comestible->spoils - 5_hours);
            B.mod_rot(5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged the same to the day but different numbers of seconds") {
            A.mod_rot(A.type->comestible->spoils - 3_days);
            B.mod_rot(B.type->comestible->spoils - 3_days);
            B.mod_rot(-5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged a few seconds different but different days") {
            A.mod_rot(A.type->comestible->spoils - 3_days);
            B.mod_rot(B.type->comestible->spoils - 3_days);
            B.mod_rot(5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged the same to the week but different numbers of seconds") {
            A.mod_rot(A.type->comestible->spoils - 7_days);
            B.mod_rot(B.type->comestible->spoils - 7_days);
            B.mod_rot(-5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged a few seconds different but different weeks") {
            A.mod_rot(A.type->comestible->spoils - 7_days);
            B.mod_rot(B.type->comestible->spoils - 7_days);
            B.mod_rot(5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged the same to the season but different numbers of seconds") {
            A.mod_rot(A.type->comestible->spoils - calendar::season_length());
            B.mod_rot(B.type->comestible->spoils - calendar::season_length());
            B.mod_rot(-5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
        WHEN("the items are aged a few seconds different but different seasons") {
            A.mod_rot(A.type->comestible->spoils - calendar::season_length());
            B.mod_rot(B.type->comestible->spoils - calendar::season_length());
            B.mod_rot(5_turns);
            THEN("they stack") { CHECK(A.stacks_with(B)); }
        }
    }
}


TEST_CASE("magazine_copyfrom_extends", "[item]") {
    item gun("glock_19");
    CHECK(gun.magazine_compatible().count(itype_id("glockmag_test")) > 0);
    CHECK(gun.magazine_compatible().count(itype_id("glockmag")) > 0);
}

TEST_CASE("armor_override", "[item]") {
    item armor("test_override_armor");
    CHECK(armor.bullet_resist() > 100);
    CHECK(armor.cut_resist() == 0);
}

TEST_CASE("armor_override_damaged", "[item]") {
    item armor_undamaged("test_override_armor_damageable");
    item armor("test_override_armor_damageable");
    armor.inc_damage();
    CHECK(armor_undamaged.bullet_resist() > armor.bullet_resist());
}

TEST_CASE("items_have_default_attack_statblocks", "[item]") {
    item sword("test_balanced_sword");
    REQUIRE(sword.type != nullptr);
    const itype& sword_type = *sword.type;

    REQUIRE(sword_type.attacks.size() == 1);
    const attack_statblock& attack = sword_type.attacks.begin()->second;
    CHECK(attack.to_hit == sword_type.m_to_hit);
    for (const damage_unit& du : attack.damage.damage_units) {
        CHECK(du.amount == sword_type.melee[du.type]);
        CHECK(du.damage_multiplier == 1.0f);
        CHECK(du.res_mult == 1.0f);
        CHECK(du.res_pen == 0.0f);
    }
}

TEST_CASE("stacking_corpses", "[item]") {
    item& human_corpse1 = *item::make_corpse();
    item& human_corpse2 = *item::make_corpse();
    item& non_human_corpse1 = *item::make_corpse(mtype_id("mon_dog"));
    item& non_human_corpse2 = *item::make_corpse(mtype_id("mon_rabbit"));
    item not_a_corpse("test_rock");

    WHEN("not all corpses") {
        THEN("corpses only stacks with corpses") {
            CHECK(human_corpse1.stacks_with(human_corpse2));
            CHECK(!human_corpse1.stacks_with(not_a_corpse));
        }
    }

    WHEN("corpse type different") {
        THEN("they don't stack") { CHECK(!human_corpse1.stacks_with(non_human_corpse1)); }
    }

    WHEN("corpses differently damaged") {
        human_corpse2.inc_damage();
        THEN("should still stack") { CHECK(human_corpse1.stacks_with(human_corpse2)); }
    }

    WHEN("default merge_comestible_mode doesn't stack corpses like rottable food") {
        merge_comestible_mode = merge_comestible_t::merge_all;

        THEN("different corpses don't stack") {
            CHECK(!non_human_corpse1.stacks_with(non_human_corpse2));
        }
    }
}

TEST_CASE("gunmod_weight_volume_test", "[item][gunmod]") {
    // All test items are defined in data/mods/TEST_DATA/items.jsonc
    // glock_19: weight=600g, volume=500ml
    // test_mod_neg_int: integral_weight=-100g, integral_volume=-100ml
    // test_mod_mult: weight_multiplier=0.90, volume_multiplier=0.90
    // test_mod_clamp: integral_weight=-999g, integral_volume=-999ml

    SECTION("negative integral modifier reduces gun weight and volume") {
        detached_ptr<item> gun = item::spawn("glock_19");
        REQUIRE(gun);

        const units::mass w0 = gun->weight();
        const units::volume v0 = gun->volume();
        INFO("base weight: " << w0 << "  base volume: " << v0);

        detached_ptr<item> mod = item::spawn("test_mod_neg_int");
        REQUIRE(gun->is_gunmod_compatible(*mod).success());
        gun->put_in(std::move(mod));

        CHECK(gun->weight() == w0 - 100_gram);
        CHECK(gun->volume() == v0 - 100_ml);
    }

    SECTION("multiplier modifier reduces gun weight and volume") {
        detached_ptr<item> gun = item::spawn("glock_19");
        REQUIRE(gun);

        const units::mass w0 = gun->weight();
        const units::volume v0 = gun->volume();

        detached_ptr<item> mod = item::spawn("test_mod_mult");
        REQUIRE(gun->is_gunmod_compatible(*mod).success());
        gun->put_in(std::move(mod));

        CHECK(gun->weight() == w0 * 9 / 10);
        CHECK(gun->volume() == v0 * 9 / 10);
    }

    SECTION("both mods together apply multiplicative then additive") {
        detached_ptr<item> gun = item::spawn("glock_19");
        REQUIRE(gun);

        const units::mass w0 = gun->weight();
        const units::volume v0 = gun->volume();

        detached_ptr<item> mod_mult = item::spawn("test_mod_mult");
        REQUIRE(gun->is_gunmod_compatible(*mod_mult).success());
        gun->put_in(std::move(mod_mult));

        detached_ptr<item> mod_neg = item::spawn("test_mod_neg_int");
        REQUIRE(gun->is_gunmod_compatible(*mod_neg).success());
        gun->put_in(std::move(mod_neg));

        CHECK(gun->weight() == w0 * 9 / 10 - 100_gram);
        CHECK(gun->volume() == v0 * 9 / 10 - 100_ml);
    }

    SECTION("clamping at 1 percent prevents near-zero values") {
        detached_ptr<item> gun = item::spawn("glock_19");
        REQUIRE(gun);

        const units::mass w0 = gun->weight();
        const units::volume v0 = gun->volume();

        detached_ptr<item> mod = item::spawn("test_mod_clamp");
        REQUIRE(gun->is_gunmod_compatible(*mod).success());
        gun->put_in(std::move(mod));

        CHECK(gun->weight() == std::max(w0 - 999_gram, w0 / 100));
        CHECK(gun->volume() == std::max(v0 - 999_ml, v0 / 100));
    }
}

/// Checks that a new disposable battery stacks with one that got its charge through ammo_set.
/// Light disposable cells have NO_UNLOAD, so ammo_set marks their charge IRREMOVABLE.
/// Before the fix, a new cell got its default charge without this flag, and the two cells did not
/// stack. A welding tank is also NO_UNLOAD. Its gas must keep its weight in a new and a refilled
/// tank.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/2483
TEST_CASE("stacks_new_disposable_batteries_with_refilled_ones", "[item][stacking]") {
    auto& fresh = *item::spawn_temporary("light_disposable_cell");
    auto& refilled = *item::spawn_temporary("light_disposable_cell");
    refilled.ammo_set(itype_id("battery"), 300);

    REQUIRE(fresh.ammo_remaining() == 300);
    REQUIRE(refilled.ammo_remaining() == 300);
    CHECK(fresh.weight() == refilled.weight());
    CHECK(fresh.stacks_with(refilled));

    auto& tank = *item::spawn_temporary("weldtank");
    auto& refilled_tank = *item::spawn_temporary("weldtank");
    refilled_tank.ammo_set(itype_id("oxyacetylene"), tank.ammo_remaining());
    auto& empty_tank = *item::spawn_temporary("weldtank");
    empty_tank.ammo_unset();
    CHECK(tank.weight() > empty_tank.weight());
    CHECK(refilled_tank.weight() == tank.weight());
}

/// Checks that a sealed jar opens when a recipe uses charges of its contents.
/// Before the fix, the player kept a "sealed" jar after crafting took food from it, also when the
/// jar became empty. item::use_amount called on_contents_changed, and the use_charges functions
/// did not.
/// The test uses 1 and then 2 of 2 clean water charges from a sealed glass jar on the ground and
/// in a backpack on the ground (item::use_charges), and in the inventory (Character::use_charges).
/// A second sealed jar with dirty water in the inventory must stay sealed.
/// https://github.com/cataclysmbn/Cataclysm-BN/issues/3588
TEST_CASE("unseals_a_container_when_crafting_uses_its_charges", "[item][container]") {
    const auto [take, left] = GENERATE(table<int, int>({{1, 1}, {2, 0}}));
    CAPTURE(take);
    auto jar = item::spawn("jar_glass_sealed");
    jar->put_in(item::spawn("water_clean", calendar::turn, 2));

    SECTION("jar on the ground") {
        auto used = std::vector<detached_ptr<item>>{};
        auto qty = take;
        jar = item::use_charges(
            std::move(jar), itype_id("water_clean"), qty, used, tripoint_bub_ms::zero());
        REQUIRE(jar);
        CHECK(qty == 0);
        CHECK(jar->typeId() == itype_id("jar_glass"));
        CHECK(jar->contents.empty() == (left == 0));
    }
    SECTION("jar in a backpack on the ground") {
        auto& inner = *jar;
        auto bag = item::spawn("backpack");
        bag->put_in(std::move(jar));
        auto used = std::vector<detached_ptr<item>>{};
        auto qty = take;
        bag = item::use_charges(
            std::move(bag), itype_id("water_clean"), qty, used, tripoint_bub_ms::zero());
        REQUIRE(bag);
        CHECK(qty == 0);
        CHECK(inner.typeId() == itype_id("jar_glass"));
    }
    SECTION("jar in the inventory") {
        clear_avatar();
        auto& you = get_avatar();
        auto& carried = you.i_add(std::move(jar));
        auto other = item::spawn("jar_glass_sealed");
        other->put_in(item::spawn("water", calendar::turn, 2));
        auto& untouched = you.i_add(std::move(other));
        CHECK(you.use_charges(itype_id("water_clean"), take).size() == 1);
        CHECK(carried.typeId() == itype_id("jar_glass"));
        CHECK(carried.contents.empty() == (left == 0));
        CHECK(untouched.typeId() == itype_id("jar_glass_sealed"));
    }
}

/// Loads TEST_DATA copies of a shield that covers one arm and one hand.
/// Expects copies that cover only the torso to lose the "either side" mark,
/// and copies that still cover one arm to keep it.
/// Before the fix, the loader only added the mark, so a torso item copied from a shield
/// said it "can be worn on either side of the body".
TEST_CASE("reads_sides_from_own_covers_for_copied_armor", "[item][armor][issue_2939]") {
    const auto sided = [](const char* id) { return item::spawn_temporary(id)->is_sided(); };
    REQUIRE(sided("test_sided_shield"));
    CHECK_FALSE(sided("test_torso_from_sided"));
    CHECK_FALSE(sided("test_portions_from_sided"));
    CHECK(sided("test_arm_leg_from_sided"));
    CHECK(sided("test_inherit_from_sided"));
    CHECK(sided("test_head_from_sided_portions"));
}

TEST_CASE("conservative_use_of_sealed_containers", "[item][container]") {
    clear_avatar();
    auto& you = get_avatar();

    SECTION("opened container is used before a sealed one") {
        auto sealed = item::spawn("jar_glass_sealed");
        sealed->put_in(item::spawn("water_clean", calendar::turn, 2));
        auto& sealed_ref = you.i_add(std::move(sealed));
        auto opened = item::spawn("jar_glass");
        opened->put_in(item::spawn("water_clean", calendar::turn, 2));
        auto& opened_ref = you.i_add(std::move(opened));

        CHECK(you.use_charges(itype_id("water_clean"), 1).size() == 1);

        CHECK(opened_ref.charges_of(itype_id("water_clean")) == 1);
        CHECK(sealed_ref.typeId() == itype_id("jar_glass_sealed"));
    }

    SECTION("oldest opened contents are used first") {
        auto newer = item::spawn("jar_glass");
        newer->put_in(item::spawn("jam_fruit", calendar::turn, 2));
        auto& newer_ref = you.i_add(std::move(newer));
        auto older = item::spawn("jar_glass");
        older->put_in(item::spawn("jam_fruit", calendar::turn - 10_days, 2));
        auto& older_ref = you.i_add(std::move(older));

        CHECK(you.use_charges(itype_id("jam_fruit"), 1).size() == 1);

        CHECK(older_ref.charges_of(itype_id("jam_fruit")) == 1);
        CHECK(newer_ref.charges_of(itype_id("jam_fruit")) == 2);
    }

    SECTION("sealed container is used when nothing is opened") {
        auto sealed = item::spawn("jar_glass_sealed");
        sealed->put_in(item::spawn("water_clean", calendar::turn, 2));
        auto& sealed_ref = you.i_add(std::move(sealed));

        CHECK(you.use_charges(itype_id("water_clean"), 1).size() == 1);

        CHECK(sealed_ref.typeId() == itype_id("jar_glass"));
        CHECK(sealed_ref.charges_of(itype_id("water_clean")) == 1);
    }

    SECTION("sealed container is opened when opened ones lack charges") {
        auto sealed = item::spawn("jar_glass_sealed");
        sealed->put_in(item::spawn("water_clean", calendar::turn, 2));
        auto& sealed_ref = you.i_add(std::move(sealed));
        auto opened = item::spawn("jar_glass");
        opened->put_in(item::spawn("water_clean", calendar::turn, 1));
        auto& opened_ref = you.i_add(std::move(opened));

        CHECK(you.use_charges(itype_id("water_clean"), 2).size() == 2);

        CHECK(opened_ref.charges_of(itype_id("water_clean")) == 0);
        CHECK(sealed_ref.typeId() == itype_id("jar_glass"));
        CHECK(sealed_ref.charges_of(itype_id("water_clean")) == 1);
    }

    SECTION("multiple sealed containers are opened in order") {
        auto opened = item::spawn("jar_glass");
        opened->put_in(item::spawn("water_clean", calendar::turn, 1));
        auto& opened_ref = you.i_add(std::move(opened));
        auto sealed_a = item::spawn("jar_glass_sealed");
        sealed_a->put_in(item::spawn("water_clean", calendar::turn, 2));
        auto& sealed_a_ref = you.i_add(std::move(sealed_a));
        auto sealed_b = item::spawn("jar_glass_sealed");
        sealed_b->put_in(item::spawn("water_clean", calendar::turn, 2));
        auto& sealed_b_ref = you.i_add(std::move(sealed_b));

        CHECK(you.use_charges(itype_id("water_clean"), 4).size() == 3);

        CHECK(opened_ref.charges_of(itype_id("water_clean")) == 0);
        CHECK(sealed_a_ref.typeId() == itype_id("jar_glass"));
        CHECK(sealed_a_ref.charges_of(itype_id("water_clean")) == 0);
        CHECK(sealed_b_ref.typeId() == itype_id("jar_glass"));
        CHECK(sealed_b_ref.charges_of(itype_id("water_clean")) == 1);
    }

    SECTION("request larger than available charges leaves a remainder") {
        auto opened = item::spawn("jar_glass");
        opened->put_in(item::spawn("water_clean", calendar::turn, 1));
        auto& opened_ref = you.i_add(std::move(opened));
        auto sealed = item::spawn("jar_glass_sealed");
        sealed->put_in(item::spawn("water_clean", calendar::turn, 2));
        auto& sealed_ref = you.i_add(std::move(sealed));

        const auto consumed = you.use_charges(itype_id("water_clean"), 10);

        CHECK(consumed.size() == 2);
        CHECK(consumed[0]->charges + consumed[1]->charges == 3);
        CHECK(opened_ref.charges_of(itype_id("water_clean")) == 0);
        CHECK(sealed_ref.typeId() == itype_id("jar_glass"));
        CHECK(sealed_ref.charges_of(itype_id("water_clean")) == 0);
    }

    SECTION("nested containers through item::use_charges prefer the opened one") {
        auto bag = item::spawn("backpack");
        auto sealed = item::spawn("jar_glass_sealed");
        sealed->put_in(item::spawn("water_clean", calendar::turn, 2));
        bag->put_in(std::move(sealed));
        auto opened = item::spawn("jar_glass");
        opened->put_in(item::spawn("water_clean", calendar::turn, 2));
        bag->put_in(std::move(opened));

        auto used = std::vector<detached_ptr<item>>{};
        auto qty = 1;
        bag = item::use_charges(
            std::move(bag), itype_id("water_clean"), qty, used, tripoint_bub_ms::zero());
        REQUIRE(bag);
        CHECK(qty == 0);

        const auto sealed_jars = bag->items_with([](const item& e) {
            return e.typeId() == itype_id("jar_glass_sealed");
        });
        REQUIRE(sealed_jars.size() == 1);
        CHECK(sealed_jars.front()->charges_of(itype_id("water_clean")) == 2);
        const auto opened_jars = bag->items_with([](const item& e) {
            return e.typeId() == itype_id("jar_glass");
        });
        REQUIRE(opened_jars.size() == 1);
        CHECK(opened_jars.front()->charges_of(itype_id("water_clean")) == 1);
    }
}
