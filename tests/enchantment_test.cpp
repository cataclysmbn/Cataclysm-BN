#include "../src/map/map.h"
#include "catch/catch.hpp"
#include "enchantments/enchantment.h"
#include "enchantments/enchantment_value.h"
#include "item.h"
#include "magic/magic.h"
#include "map_helpers.h"
#include "options.h"
#include "options_helpers.h"
#include "player.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "weather/weather.h"

static trait_id trait_CARNIVORE("CARNIVORE");
static efftype_id effect_debug_clairvoyance("debug_clairvoyance");

static void advance_turn(Character& you) {
    you.process_turn();
    you.process_items();
    calendar::turn += 1_turns;
}

static auto give_item(Character& you, const std::string& item_id) -> item& {
    detached_ptr<item> det = item::spawn(item_id);
    item& ret = *det;
    you.i_add(std::move(det));
    you.recalculate_enchantment_cache();
    return ret;
}

static auto wear_item(Character& you, const std::string& item_id) -> item& {
    detached_ptr<item> det = item::spawn(item_id);
    item& ret = *det;
    you.wear_item(std::move(det), false);
    you.recalculate_enchantment_cache();
    return ret;
}

static void clear_items(Character& you) {
    you.inv_clear();
    you.recalculate_enchantment_cache();
}

TEST_CASE("Enchantments grant mutations", "[magic][enchantment][trait][mutation]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    advance_turn(you);

    std::string s_relic = "test_relic_gives_trait";

    WHEN("Character doesn't have trait") {
        REQUIRE(!you.has_trait(trait_CARNIVORE));
        AND_WHEN("Character receives relic") {
            give_item(you, s_relic);
            THEN("Character gains trait") { CHECK(you.has_trait(trait_CARNIVORE)); }
            AND_WHEN("Turn passes") {
                advance_turn(you);
                THEN("Character still has trait") { CHECK(you.has_trait(trait_CARNIVORE)); }
                AND_WHEN("Character loses relic") {
                    clear_items(you);
                    THEN("Character loses trait") { CHECK_FALSE(you.has_trait(trait_CARNIVORE)); }
                    AND_WHEN("Turn passes") {
                        advance_turn(you);
                        THEN("Character still has no trait") {
                            CHECK_FALSE(you.has_trait(trait_CARNIVORE));
                        }
                    }
                }
            }
        }
    }

    WHEN("Character has trait") {
        you.set_mutation(trait_CARNIVORE);
        REQUIRE(you.has_trait(trait_CARNIVORE));
        AND_WHEN("Character receives relic") {
            give_item(you, s_relic);
            THEN("Nothing changes") { CHECK(you.has_trait(trait_CARNIVORE)); }
            AND_WHEN("Turn passes") {
                advance_turn(you);
                THEN("Nothing changes") { CHECK(you.has_trait(trait_CARNIVORE)); }
                AND_WHEN("Character loses relic") {
                    clear_items(you);
                    THEN("Nothing changes") { CHECK(you.has_trait(trait_CARNIVORE)); }
                    AND_WHEN("Turn passes") {
                        advance_turn(you);
                        THEN("Nothing changes") { CHECK(you.has_trait(trait_CARNIVORE)); }
                    }
                }
            }
        }
    }
}

TEST_CASE("Enchantments apply effects", "[magic][enchantment][effect]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    advance_turn(you);

    std::string s_relic = "architect_cube";

    // TODO: multiple enchantments apply same effect of
    //       same or different intensity
    // TODO: enchantments apply effect while char already has effect of
    //       same, stronger or weaker intensity

    WHEN("Character doesn't have effect") {
        REQUIRE(!you.has_effect(effect_debug_clairvoyance));
        AND_WHEN("Character receives relic") {
            give_item(you, s_relic);
            THEN("Character gains the effect.") {
                CHECK(you.has_effect(effect_debug_clairvoyance));
            }
            AND_WHEN("Turn passes") {
                advance_turn(you);
                THEN("Character still has effect") {
                    CHECK(you.has_effect(effect_debug_clairvoyance));
                }
                AND_WHEN("Character loses relic") {
                    clear_items(you);
                    THEN("Character loses effect") {
                        CHECK_FALSE(you.has_effect(effect_debug_clairvoyance));
                    }
                    AND_WHEN("Turn passes") {
                        advance_turn(you);
                        THEN("Character still doesnt have effect") {
                            CHECK_FALSE(you.has_effect(effect_debug_clairvoyance));
                        }
                    }
                }
            }
        }
    }
}

static void tests_stats(
    Character& you, int s_base, int d_base, int p_base, int i_base, int s_exp, int d_exp, int p_exp,
    int i_exp) {
    you.str_max = s_base;
    you.dex_max = d_base;
    you.per_max = p_base;
    you.int_max = i_base;

    advance_turn(you);

    auto check_stats = [&](int s, int d, int p, int i) {
        REQUIRE(you.get_str_base() == s_base);
        REQUIRE(you.get_dex_base() == d_base);
        REQUIRE(you.get_per_base() == p_base);
        REQUIRE(you.get_int_base() == i_base);

        CHECK(you.get_str() == s);
        CHECK(you.get_dex() == d);
        CHECK(you.get_per() == p);
        CHECK(you.get_int() == i);
    };
    auto check_stats_base = [&]() { check_stats(s_base, d_base, p_base, i_base); };

    check_stats_base();

    std::string s_relic = "test_relic_mods_stats";

    WHEN("Character receives relic") {
        give_item(you, s_relic);
        THEN("Stats remain unchanged") { check_stats_base(); }
        AND_WHEN("Turn passes") {
            advance_turn(you);
            THEN("Stats are modified and don't overflow") {
                check_stats(s_exp, d_exp, p_exp, i_exp);
            }
            AND_WHEN("Character loses relic") {
                clear_items(you);
                THEN("Stats remain unchanged") { check_stats(s_exp, d_exp, p_exp, i_exp); }
                AND_WHEN("Turn passes") {
                    advance_turn(you);
                    THEN("Stats return to normal") { check_stats_base(); }
                }
            }
        }
    }
}

TEST_CASE("Enchantments modify stats", "[magic][enchantment][character]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    SECTION("base stats 8") { tests_stats(you, 8, 8, 8, 8, 20, 6, 5, 0); }
    SECTION("base stats 12") { tests_stats(you, 12, 12, 12, 12, 28, 10, 7, 1); }
    SECTION("base stats 4") { tests_stats(you, 4, 4, 4, 4, 12, 2, 3, 0); }
}

static void tests_speed(Character& you, int sp_base, int sp_exp) {
    you.set_speed_base(sp_base);
    you.set_speed_bonus(0);

    you.set_moves(0);
    advance_turn(you);

    std::string s_relic = "test_relic_mods_speed";

    auto check_speed = [&](int speed, int moves) {
        REQUIRE(you.get_speed_base() == sp_base);
        REQUIRE(you.get_speed() == speed);
        REQUIRE(you.get_moves() == moves);
    };
    auto check_speed_is_base = [&] { check_speed(sp_base, sp_base); };

    WHEN("Character has no relics") {
        THEN("Speed and moves gain equel base") { check_speed_is_base(); }
    }
    WHEN("Character receives relic") {
        give_item(you, s_relic);
        THEN("Nothing changes") { check_speed_is_base(); }
        AND_WHEN("Turn passes") {
            you.set_moves(0);
            advance_turn(you);
            THEN("Speed changes, moves gain changes") { check_speed(sp_exp, sp_exp); }
            AND_WHEN("Character loses relic") {
                clear_items(you);
                THEN("Nothing changes") { check_speed(sp_exp, sp_exp); }
                AND_WHEN("Turn passes") {
                    you.set_moves(0);
                    advance_turn(you);
                    THEN("Speed and moves gain return to normal") { check_speed_is_base(); }
                }
            }
        }
    }
    WHEN("Character receives 10 relics") {
        for (int i = 0; i < 10; i++) { give_item(you, s_relic); }
        THEN("Nothing changes") { check_speed_is_base(); }
        AND_WHEN("Turn passes") {
            you.set_moves(0);
            advance_turn(you);
            THEN("Speed and moves gain do not fall below 25% of base") {
                check_speed(sp_base / 4, sp_base / 4);
            }
        }
    }
}

TEST_CASE("Enchantments modify speed", "[magic][enchantment][speed]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    SECTION("base = 100") { tests_speed(you, 100, 75); }
    SECTION("base = 80") { tests_speed(you, 80, 65); }
    SECTION("base = 120") { tests_speed(you, 120, 85); }
}

static void tests_attack_cost(
    Character& you, const item& weap, int item_atk_cost, int char_atk_cost, int exp_char_atk_cost) {
    advance_turn(you);

    REQUIRE(weap.attack_cost() == item_atk_cost);
    REQUIRE(you.attack_cost(weap) == char_atk_cost);

    std::string s_relic = "test_relic_mods_atk_cost";

    WHEN("Character receives relic") {
        give_item(you, s_relic);
        THEN("Attack cost changes") { CHECK(you.attack_cost(weap) == exp_char_atk_cost); }
        AND_WHEN("Character loses relic") {
            clear_items(you);
            THEN("Attack cost returns to normal") { CHECK(you.attack_cost(weap) == char_atk_cost); }
        }
    }
    WHEN("Character receives 10 relics") {
        for (int i = 0; i < 10; i++) { give_item(you, s_relic); }
        THEN("Attack cost does not drop below 25") { CHECK(you.attack_cost(weap) == 25); }
    }
}

TEST_CASE("Enchantments modify attack cost", "[magic][enchantment][melee]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    SECTION("normal sword") {
        tests_attack_cost(you, *item::spawn_temporary("test_normal_sword"), 101, 82, 66);
    }
    SECTION("normal sword + ITEM_ATTACK_COST") {
        tests_attack_cost(you, *item::spawn_temporary("test_relic_sword"), 86, 78, 63);
    }
}

static void tests_move_cost(Character& you, int tile_move_cost, int move_cost, int exp_move_cost) {
    advance_turn(you);

    std::string s_relic = "test_relic_mods_mv_cost";

    REQUIRE(you.run_cost(tile_move_cost) == move_cost);

    WHEN("Character receives relic") {
        give_item(you, s_relic);
        THEN("Move cost changes") { CHECK(you.run_cost(tile_move_cost) == exp_move_cost); }
        AND_WHEN("Character loses relic") {
            clear_items(you);
            THEN("Move cost goes back to normal") {
                CHECK(you.run_cost(tile_move_cost) == move_cost);
            }
        }
    }
    WHEN("Character receives 15 relics") {
        for (int i = 0; i < 15; i++) { give_item(you, s_relic); }
        THEN("Move cost does not drop below 20") { CHECK(you.run_cost(tile_move_cost) == 20); }
    }
    WHEN("Character receives 15 relics with lowered minimum move cost") {
        override_option opt("MIN_MOVE_COST", "1");
        for (int i = 0; i < 15; i++) { give_item(you, s_relic); }
        THEN("Move cost drops to 1") { CHECK(you.run_cost(tile_move_cost) == 1); }
    }
}

TEST_CASE("Enchantments modify move cost", "[magic][enchantment][move]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    SECTION("Naked character") {
        SECTION("tile move cost = 100") { tests_move_cost(you, 100, 100, 90); }
        SECTION("tile move cost = 120") { tests_move_cost(you, 120, 120, 108); }
    }
    SECTION("Naked character with PADDED_FEET") {
        trait_id tr("PADDED_FEET");
        you.set_mutation(tr);
        REQUIRE(you.has_trait(tr));

        SECTION("tile move cost = 100") { tests_move_cost(you, 100, 90, 81); }
        SECTION("tile move cost = 120") { tests_move_cost(you, 120, 108, 97); }
    }
}

static void tests_metabolic_rate(Character& you, float norm, float exp) {
    advance_turn(you);

    std::string s_relic = "test_relic_mods_metabolism";

    REQUIRE(you.metabolic_rate_base() == Approx(norm));

    WHEN("Character receives relic") {
        give_item(you, s_relic);
        THEN("Metabolic rate changes") {
            CHECK(you.metabolic_rate_base() == Approx(exp));
            AND_WHEN("Character loses relic") {
                clear_items(you);
                THEN("Metabolic rate goes back to normal") {
                    CHECK(you.metabolic_rate_base() == Approx(norm));
                }
            }
        }
    }
    WHEN("Character receives 15 relics") {
        for (int i = 0; i < 15; i++) { give_item(you, s_relic); }
        THEN("Metabolic rate does not go below 0") {
            CHECK(you.metabolic_rate_base() == Approx(0.0f));
        }
    }
}

TEST_CASE("Enchantments modify metabolic rate", "[magic][enchantment][metabolism]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    advance_turn(you);

    const float normal_mr = get_option<float>("PLAYER_HUNGER_RATE");
    REQUIRE(you.metabolic_rate_base() == normal_mr);
    REQUIRE(normal_mr == 1.0f);

    SECTION("Clean character") { tests_metabolic_rate(you, 1.0f, 0.9f); }
    SECTION("Character with HUNGER trait") {
        trait_id tr("HUNGER");
        you.set_mutation(tr);
        REQUIRE(you.has_trait(tr));

        tests_metabolic_rate(you, 1.5f, 1.35f);
    }
}

struct mana_test_case {
    int idx;
    int intellect;
    int norm_cap;
    int exp_cap;
    double norm_regen_amt_8h;
    double exp_regen_amt_8h;
};

static const std::vector<mana_test_case> mana_test_data = {{
    {0, 8, 1000, 800, 1000.0, 560.0},
    {1, 12, 1400, 1080, 1400.0, 686.0},
}};

static void tests_mana_pool(Character& you, const mana_test_case& t) {
    double norm_regen_rate = t.norm_regen_amt_8h / to_turns<double>(time_duration::from_hours(8));
    double exp_regen_rate = t.exp_regen_amt_8h / to_turns<double>(time_duration::from_hours(8));

    advance_turn(you);

    you.int_max = t.intellect;
    you.int_cur = you.int_max;
    REQUIRE(you.get_int() == t.intellect);

    REQUIRE(you.magic->max_mana(you) == t.norm_cap);
    REQUIRE(you.magic->mana_regen_rate(you) == Approx(norm_regen_rate));

    const std::string s_relic = "test_relic_mods_manapool";

    WHEN("Character receives relic") {
        give_item(you, s_relic);
        THEN("Mana pool capacity and regen rate change") {
            CHECK(you.magic->max_mana(you) == t.exp_cap);
            CHECK(you.magic->mana_regen_rate(you) == Approx(exp_regen_rate));
            AND_WHEN("Character loses relic") {
                clear_items(you);
                THEN("Mana pool capacity and regen rate go back to normal") {
                    REQUIRE(you.magic->max_mana(you) == t.norm_cap);
                    REQUIRE(you.magic->mana_regen_rate(you) == Approx(norm_regen_rate));
                }
            }
        }
    }
    WHEN("Character receives 10 relics") {
        for (int i = 0; i < 10; i++) { give_item(you, s_relic); }
        THEN("Mana pool capacity and regen rate don't drop below 0") {
            REQUIRE(you.magic->max_mana(you) == 0);
            REQUIRE(you.magic->mana_regen_rate(you) == Approx(0.0));
        }
    }
}

static void tests_mana_pool_section(const mana_test_case& t) {
    CAPTURE(t.idx);

    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    tests_mana_pool(you, t);
}

TEST_CASE("Mana pool", "[magic][enchantment][mana]") {
    clear_all_state();
    for (const mana_test_case& it : mana_test_data) { tests_mana_pool_section(it); }
}

static auto measure_stamina_gain_rate(Character& you) -> float {
    int gained_total = 0;
    // Stamina regen rate is supposed to decrease over time as character gains stamina,
    // so we measure 100 times on same level instead of doing update_stamina( 100 )
    for (int i = 0; i < 100; i++) {
        you.set_stamina(0);
        if (you.get_stamina() != 0) {
            // Hide this behind an if check to avoid spamming check counter
            REQUIRE(you.get_stamina() == 0);
        }
        you.update_stamina(1);
        gained_total += you.get_stamina();
    }
    return gained_total / 100.0f;
}

static void tests_stamina(
    Character& you, int cap_norm, int cap_exp, float rate_norm, float rate_exp) {
    advance_turn(you);

    std::string s_relic = "test_relic_mods_stamina";

    REQUIRE(you.get_stamina_max() == cap_norm);
    REQUIRE(measure_stamina_gain_rate(you) == Approx(rate_norm));

    WHEN("Character receives relic") {
        give_item(you, s_relic);
        THEN("Stamina cap changes") {
            CHECK(you.get_stamina_max() == cap_exp);
            AND_WHEN("Character loses relic") {
                clear_items(you);
                THEN("Stamina cap goes back to normal") {
                    CHECK(you.get_stamina_max() == cap_norm);
                }
            }
        }
        THEN("Stamina gain rate changes") {
            CHECK(measure_stamina_gain_rate(you) == Approx(rate_exp));
            AND_WHEN("Character loses relic") {
                clear_items(you);
                THEN("Stamina gain rate goes back to normal") {
                    CHECK(measure_stamina_gain_rate(you) == Approx(rate_norm));
                }
            }
        }
    }
    WHEN("Character receives 15 relics") {
        for (int i = 0; i < 15; i++) { give_item(you, s_relic); }
        THEN("Stamina cap does not go below 0.1 of PLAYER_MAX_STAMINA") {
            const int base_cap = get_option<int>("PLAYER_MAX_STAMINA");
            CHECK(you.get_stamina_max() == (base_cap / 10));
        }
        THEN("Stamina gain rate does not go below 0") {
            CHECK(measure_stamina_gain_rate(you) == Approx(0.0f));
        }
    }
}

TEST_CASE("Enchantments modify stamina", "[magic][enchantment][stamina]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    advance_turn(you);

    REQUIRE(you.get_stim() == 0);

    const int normal_cap = get_option<int>("PLAYER_MAX_STAMINA");
    REQUIRE(normal_cap == 10000);
    REQUIRE(you.get_stamina_max() == normal_cap);

    const float normal_rate = get_option<float>("PLAYER_BASE_STAMINA_REGEN_RATE");
    REQUIRE(normal_rate == Approx(20.0f));
    REQUIRE(measure_stamina_gain_rate(you) == Approx(normal_rate));

    you.set_stamina(0);
    REQUIRE(you.get_stamina() == 0);

    SECTION("Clean character") { tests_stamina(you, 10000, 9000, 20.0f, 18.0f); }
    SECTION("Character with GOODCARDIO trait") {
        trait_id tr("GOODCARDIO");
        you.set_mutation(tr);
        REQUIRE(you.has_trait(tr));

        tests_stamina(you, 12500, 11250, 25.0f, 23.0f);
    }
    SECTION("Character with PERSISTENCE_HUNTER trait") {
        trait_id tr("PERSISTENCE_HUNTER");
        you.set_mutation(tr);
        REQUIRE(you.has_trait(tr));

        tests_stamina(you, 10000, 9000, 22.0f, 20.0f);
    }
    SECTION("Character with GOODCARDIO and PERSISTENCE_HUNTER traits") {
        {
            trait_id tr("GOODCARDIO");
            you.set_mutation(tr);
            REQUIRE(you.has_trait(tr));
        }
        {
            trait_id tr("PERSISTENCE_HUNTER");
            you.set_mutation(tr);
            REQUIRE(you.has_trait(tr));
        }
        tests_stamina(you, 12500, 11250, 27.0f, 25.0f);
    }
}

template <typename F>
static void tests_need_rate(
    Character& you, const std::string& s_relic, float norm, float exp, F getter) {
    advance_turn(you);

    REQUIRE(getter(you) == Approx(norm));

    WHEN("Character receives relic") {
        give_item(you, s_relic);
        THEN("Need rate changes") {
            CHECK(getter(you) == Approx(exp));
            AND_WHEN("Character loses relic") {
                clear_items(you);
                THEN("Need rate goes back to normal") { CHECK(getter(you) == Approx(norm)); }
            }
        }
    }
    WHEN("Character receives 15 relics") {
        for (int i = 0; i < 15; i++) { give_item(you, s_relic); }
        THEN("Need rate does not go below 0") { CHECK(getter(you) == Approx(0.0f)); }
    }
}

TEST_CASE("Enchantments modify thirst rate", "[magic][enchantment][thirst]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    advance_turn(you);

    std::string s_relic = "test_relic_mods_thirst";
    const auto getter = [](const Character& you) -> float { return you.calc_needs_rates().thirst; };

    const float normal_rate = get_option<float>("PLAYER_THIRST_RATE");
    REQUIRE(normal_rate == Approx(1.0f));
    REQUIRE(getter(you) == Approx(normal_rate));

    SECTION("Clean character") { tests_need_rate(you, s_relic, 1.0f, 0.9f, getter); }
    SECTION("Character with THIRST trait") {
        trait_id tr("THIRST");
        you.set_mutation(tr);
        REQUIRE(you.has_trait(tr));

        tests_need_rate(you, s_relic, 1.5f, 1.35f, getter);
    }
}

TEST_CASE("Enchantments modify fatigue rate", "[magic][enchantment][fatigue]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    advance_turn(you);

    std::string s_relic = "test_relic_mods_fatigue";
    const auto getter = [](const Character& you) -> float {
        return you.calc_needs_rates().fatigue;
    };

    const float normal_rate = get_option<float>("PLAYER_THIRST_RATE");
    REQUIRE(normal_rate == Approx(1.0f));
    REQUIRE(getter(you) == Approx(normal_rate));

    SECTION("Clean character") { tests_need_rate(you, s_relic, 1.0f, 0.9f, getter); }
    SECTION("Character with WAKEFUL trait") {
        trait_id tr("WAKEFUL");
        you.set_mutation(tr);
        REQUIRE(you.has_trait(tr));

        tests_need_rate(you, s_relic, 0.85f, 0.765f, getter);
    }
}

static void check_num_dodges(const Character& you, int num) {
    CHECK(you.get_num_dodges() == num);
    CHECK(you.dodges_left == num);
}

static void tests_num_dodges(Character& you) {
    // Must have some moves to gain dodges
    you.moves = 1;
    you.dodges_left = 0;

    advance_turn(you);

    REQUIRE(you.get_num_dodges_base() == 1);
    REQUIRE(you.get_num_dodges_bonus() == 0);
    REQUIRE(you.get_num_dodges() == 1);
    REQUIRE(you.dodges_left == 1);

    std::string s_relic = "test_relic_mods_dodges";

    WHEN("Character has no relics") {
        THEN("Dodges bonus remain unaffected") {
            you.moves = 1;
            you.dodges_left = 0;
            advance_turn(you);
            check_num_dodges(you, 1);
        }
    }
    WHEN("Character receives relic") {
        give_item(you, s_relic);
        THEN("Nothing changes") { check_num_dodges(you, 1); }
        AND_WHEN("Turn passes") {
            you.moves = 1;
            you.dodges_left = 0;
            advance_turn(you);
            THEN("Dodge bonus changes, dodges increase") { check_num_dodges(you, 2); }
            AND_WHEN("Character loses relic") {
                clear_items(you);
                THEN("Nothing changes") { check_num_dodges(you, 2); }
                AND_WHEN("Turn passes") {
                    you.moves = 1;
                    you.dodges_left = 0;
                    advance_turn(you);
                    THEN("Dodge bonus and dodge gain return to normal") {
                        check_num_dodges(you, 1);
                    }
                }
            }
        }
    }
    WHEN("Character receives 10 relics") {
        for (int i = 0; i < 10; i++) { give_item(you, s_relic); }
        THEN("Nothing changes") { check_num_dodges(you, 1); }
        AND_WHEN("Turn passes") {
            you.moves = 1;
            you.dodges_left = 0;
            advance_turn(you);
            THEN("Dodge bonus and dodge gain increase by 10") { check_num_dodges(you, 11); }
        }
    }
}

TEST_CASE("Enchantments grant bonus dodges", "[magic][enchantment][dodge]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    tests_num_dodges(you);
}

TEST_CASE("Item enchantments modify item damage", "[magic][enchantment]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    SECTION("Cut damage") {
        item& base = give_item(you, "test_balanced_sword");
        item& impr = give_item(you, "test_relic_mods_cut_dmg");

        REQUIRE(base.damage_melee(damage_type::DT_CUT) == 32);
        CHECK(impr.damage_melee(damage_type::DT_CUT) == 17);
    }
    SECTION("Stab damage") {
        item& base = give_item(you, "test_screwdriver");
        item& impr = give_item(you, "test_relic_mods_stab_dmg");

        REQUIRE(base.damage_melee(damage_type::DT_STAB) == 6);
        CHECK(impr.damage_melee(damage_type::DT_STAB) == 4);
    }
    SECTION("Bash damage") {
        item& base = give_item(you, "test_halligan");
        item& impr = give_item(you, "test_relic_mods_bash_dmg");

        REQUIRE(base.damage_melee(damage_type::DT_BASH) == 20);
        CHECK(impr.damage_melee(damage_type::DT_BASH) == 11);
    }
}

static auto calc_damage_absorb(Character& you, damage_type dt, int amount) -> int {
    static const bodypart_id torso("torso");
    damage_instance dmg(dt, amount);
    you.absorb_hit(torso, dmg);
    assert(dmg.damage_units.size() == 1);
    return amount - dmg.damage_units[0].amount;
}

TEST_CASE("Armor enchantments", "[magic][enchantment][armor]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    REQUIRE(calc_damage_absorb(you, damage_type::DT_CUT, 10) == 0);
    REQUIRE(calc_damage_absorb(you, damage_type::DT_BASH, 10) == 0);
    REQUIRE(calc_damage_absorb(you, damage_type::DT_STAB, 10) == 0);

    SECTION("Armor item with no enchantments") {
        wear_item(you, "test_hazmat_suit");

        SECTION("Cut") {
            // 10 (incoming) - 4 (base item cut armor) = 6 (4 absorbed)
            CHECK(calc_damage_absorb(you, damage_type::DT_CUT, 10) == 4);
        }
        SECTION("Bash") {
            // 10 (incoming) - 4 (base item bash armor) = 6 (4 absorbed)
            CHECK(calc_damage_absorb(you, damage_type::DT_BASH, 10) == 4);
        }
        SECTION("Stab") {
            // 10 (incoming) - 3 (base item stab armor) = 7 (3 absorbed)
            CHECK(calc_damage_absorb(you, damage_type::DT_STAB, 10) == 3);
        }
    }

    SECTION("Armor item with enchantment that trades bash armor for cut armor") {
        wear_item(you, "test_relic_item_armor_mod");

        SECTION("Cut") {
            // 10 (incoming) + (10 * -0.5 + 3) (enchantment) - 4 (base item cut armor) = 4 (6
            // absorbed)
            CHECK(calc_damage_absorb(you, damage_type::DT_CUT, 10) == 6);
        }
        SECTION("Bash") {
            // 10 (incoming) + (10 * 0.5 - 3) (enchantment) - 4 (base item bash armor) = 8 (2
            // absorbed)
            CHECK(calc_damage_absorb(you, damage_type::DT_BASH, 10) == 2);
        }
        SECTION("Stab") {
            // 10 (incoming) - 3 (base item stab armor) = 7 (3 absorbed)
            CHECK(calc_damage_absorb(you, damage_type::DT_STAB, 10) == 3);
        }
    }

    SECTION("Armor item with no enchantments + socks of protection ( test_relic_char_armor_mod )") {
        wear_item(you, "test_hazmat_suit");
        // The socks provide character-wide protection regardless of what body parts they cover
        wear_item(you, "test_relic_char_armor_mod");

        SECTION("Cut") {
            // 10 (incoming) + (10 * -0.5 - 2) (enchantment) - 4 (base item cut armor) = -1 (10
            // absorbed)
            CHECK(calc_damage_absorb(you, damage_type::DT_CUT, 10) == 10);
        }
        SECTION("Bash") {
            // 10 (incoming) - 4 (base item bash armor) = 6 (4 absorbed)
            CHECK(calc_damage_absorb(you, damage_type::DT_BASH, 10) == 4);
        }
        SECTION("Stab") {
            // 10 (incoming) + (10 * -0.1 - 3) (enchantment) - 3 (base item stab armor) = 3 (7
            // absorbed)
            CHECK(calc_damage_absorb(you, damage_type::DT_STAB, 10) == 7);
        }
    }

    SECTION("Armor item with no enchantments + socks of complete protection ( complete armor mod "
            ")") {
        // This is pretty much parent enchantment testing here
        wear_item(you, "test_hazmat_suit");
        // The socks provide character-wide protection regardless of what body parts they cover
        wear_item(you, "test_relic_char_all_armor_mod");

        // 10 (incoming) + (10 * -0.5 - 2) (enchantment) - 4 (base item cut armor) = -1 (10
        // absorbed) This is the same for all of them hopefully
        SECTION("Cut") { CHECK(calc_damage_absorb(you, damage_type::DT_CUT, 10) == 10); }
        SECTION("Bash") { CHECK(calc_damage_absorb(you, damage_type::DT_BASH, 10) == 10); }
        SECTION("Stab") { CHECK(calc_damage_absorb(you, damage_type::DT_STAB, 10) == 10); }
    }
}

TEST_CASE("Effect Immunity Enchantments", "[magic][enchantment][effects]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    auto antitoxin = efftype_id("antitoxin");
    REQUIRE(!you.has_effect(antitoxin));

    SECTION("Armor item with enchantment that prevents gaining antitoxin effect") {
        wear_item(you, "test_socks_of_toxicity");

        you.add_effect(antitoxin, 1_turns, bodypart_str_id::NULL_ID());
        CHECK(!you.has_effect(antitoxin));
    }

    SECTION("Lacking armor item antitoxin effect is gained") {
        you.add_effect(antitoxin, 1_turns, bodypart_str_id::NULL_ID());
        CHECK(you.has_effect(antitoxin));
    }
}

TEST_CASE("Enchantment Cancels Flags", "[magic][enchantment][flags]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    const auto& nearsighted = enchantment_flag_id("NEARSIGHTED");
    REQUIRE(!you.has_enchantment_flag(nearsighted));

    WHEN("Character receives nearsight relic") {
        wear_item(you, "test_socks_of_nearsight");
        wear_item(you, "test_socks_of_nearsight");
        THEN("They have nearsight") { REQUIRE(you.has_enchantment_flag(nearsighted)); }
        AND_WHEN("They gain one fix nearsight relic") {
            wear_item(you, "test_socks_of_anti_nearsight");
            THEN("They still have nearsight") { REQUIRE(you.has_enchantment_flag(nearsighted)); }
            AND_WHEN("They gain two fix nearsight relics") {
                wear_item(you, "test_socks_of_anti_nearsight");
                THEN("They lose nearsight") { REQUIRE(!you.has_enchantment_flag(nearsighted)); }
                AND_WHEN("They gain three fix nearsight relics") {
                    wear_item(you, "test_socks_of_anti_nearsight");
                    THEN("They have fix nearsight") {
                        REQUIRE(you.has_enchantment_flag(enchantment_flag_id("FIX_NEARSIGHTED")));
                    }
                }
            }
        }
    }
}

TEST_CASE("Skill enchantments", "[magic][enchantment][skill]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    REQUIRE(you.get_skill_level(skill_id("barter")) == 0);

    SECTION("One barter skill enchantment item") {
        // This is pretty much parent enchantment testing here
        wear_item(you, "test_relic_socks_of_speaking");

        REQUIRE(you.get_skill_level(skill_id("barter")) == 2);
    }

    SECTION("Two barter skill enchantment item") {
        // This is pretty much parent enchantment testing here
        wear_item(you, "test_relic_socks_of_speaking");
        wear_item(you, "test_relic_socks_of_speaking");

        REQUIRE(you.get_skill_level(skill_id("barter")) == 4);
    }

    SECTION("Two barter skill enchantment item and one global skill item") {
        // This is pretty much parent enchantment testing here
        wear_item(you, "test_relic_socks_of_speaking");
        wear_item(you, "test_relic_socks_of_speaking");
        wear_item(you, "test_relic_socks_of_knowledge");

        REQUIRE(you.get_skill_level(skill_id("barter")) == 6);
        REQUIRE(you.get_skill_level(skill_id("speech")) == 2);
    }
}

TEST_CASE("Value enchantment conditions", "[magic][enchantment][skill]") {
    clear_all_state();
    Character& guy = get_player_character();
    clear_character(*guy.as_player(), true);

    REQUIRE(guy.get_skill_level(skill_id("barter")) == 0);

    SECTION("One barter skill enchantment item, condition fails") {
        wear_item(guy, "test_relic_socks_of_conditional_speaking");

        REQUIRE(guy.get_skill_level(skill_id("barter")) == 0);
    }

    SECTION("One barter skill enchantment item, condition passes") {
        guy.set_value("TEST_ENCH_VAR", "TRUE");
        wear_item(guy, "test_relic_socks_of_conditional_speaking");
        wear_item(guy, "test_relic_socks_of_conditional_speaking");

        REQUIRE(guy.get_skill_level(skill_id("barter")) == 4);
    }
}

TEST_CASE("Climate Control enchantments", "[magic][enchantment]") {
    clear_all_state();
    Character& you = get_player_character();
    clear_character(*you.as_player(), true);

    REQUIRE(you.temp_corrected_by_climate_control(BODYTEMP_COLD, bodypart_id("hand_l"))
            == BODYTEMP_COLD);

    SECTION("One climate control heating item") {
        // This is pretty much cross-path parent enchantment testing here
        wear_item(you, "test_relic_socks_of_hand_climate");

        REQUIRE(you.temp_corrected_by_climate_control(BODYTEMP_COLD, bodypart_id("hand_l"))
                == BODYTEMP_COLD + 1_c_delta);
    }

    SECTION("Two climate control heating items") {
        // This is pretty much cross-path parent enchantment testing here
        wear_item(you, "test_relic_socks_of_hand_climate");
        wear_item(you, "test_relic_socks_of_hand_cold_climate");

        REQUIRE(you.temp_corrected_by_climate_control(BODYTEMP_COLD, bodypart_id("hand_l"))
                == BODYTEMP_COLD + 2_c_delta);
    }

    SECTION("Base enchantments dont stack") {
        // This is pretty much cross-path parent enchantment testing here
        wear_item(you, "test_relic_socks_of_climate");

        REQUIRE(you.temp_corrected_by_climate_control(BODYTEMP_COLD, bodypart_id("hand_l"))
                == BODYTEMP_COLD + 1_c_delta);
    }
}

/// Checks the item info text of an enchantment value that JSON loads again to add an alias.
/// TEST_DATA defines TEST_ARMOR_ELECTRIC from a suffix, then loads it again with alias
/// TEST_ARMOR_ELEC. Both show "Affects Incoming Electric Damage", not a format error such as
/// "invalid vector subscript" (issue #11107).
TEST_CASE("Enchantment value description shows suffix name after reload", "[magic][enchantment]") {
    for (const auto* id : {"TEST_ARMOR_ELECTRIC", "TEST_ARMOR_ELEC"}) {
        CAPTURE(id);
        CHECK(enchantment_value_id(id)->get_desc() == "Affects Incoming Electric Damage");
    }
}

/// Checks a mutation that conflicts with a trait from an enchantment.
/// A held relic grants test_ench_skin_given. test_ench_skin_new has the same type.
/// The relic keeps test_ench_skin_given in place, so mutate_towards returns false.
/// The character keeps test_ench_skin_given and does not get test_ench_skin_new.
/// A character can also have the same trait as a mutation. The failed call must keep that mutation.
/// See https://github.com/cataclysmbn/Cataclysm-BN/issues/5992
TEST_CASE("fails to mutate over a trait from an enchantment", "[magic][enchantment][mutation]") {
    const auto given = trait_id("test_ench_skin_given");
    clear_all_state();
    auto& you = get_player_character();
    clear_character(*you.as_player(), true);
    const auto also_mutated = GENERATE(false, true);
    CAPTURE(also_mutated);
    if (also_mutated) { you.set_mutation(given); }
    give_item(you, "test_relic_gives_skin_trait");
    REQUIRE(you.has_trait(given));

    CHECK_FALSE(you.mutate_towards(trait_id("test_ench_skin_new")));
    CHECK(you.has_trait(given));
    CHECK_FALSE(you.has_trait(trait_id("test_ench_skin_new")));
    clear_items(you);
    CHECK(you.has_trait(given) == also_mutated);
}
