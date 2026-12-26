#include "cata_utility.h"
#include "catch/catch.hpp"
#include "filesystem.h"
#include "fstream_utils.h"
#include "json.h"
#include "mod_manager.h"
#include "options.h"
#include "options_helpers.h"
#include "utils/path_info.h"
#include "world.h"
#include "worldfactory.h"

#include <algorithm>
#include <set>
#include <sstream>

TEST_CASE("json_option_definitions_are_loaded", "[options][json]") {
    auto& prompt_on_death = get_options().get_option("PROMPT_ON_CHARACTER_DEATH");
    CHECK(prompt_on_death.getType() == "bool");
    CHECK_FALSE(prompt_on_death.getDefaultText(false).empty());

    auto& default_character_name = get_options().get_option("DEF_CHAR_NAME");
    CHECK(default_character_name.getType() == "string_input");
    CHECK(default_character_name.getMaxLength() == 30);

    auto& default_character_gender = get_options().get_option("DEF_CHAR_GENDER");
    CHECK(default_character_gender.getType() == "string_select");
    CHECK(default_character_gender.getItems().size() == 2);

    auto& merge_threshold = get_options().get_option("MERGE_COMESTIBLES_THRESHOLD");
    CHECK(merge_threshold.getType() == "float");
    CHECK(merge_threshold.hasPrerequisite());
    CHECK(merge_threshold.getPrerequisite() == "MERGE_COMESTIBLES");

    auto& auto_pulp_butcher = get_options().get_option("AUTO_PULP_BUTCHER");
    CHECK(auto_pulp_butcher.getType() == "string_select");
    CHECK(auto_pulp_butcher.getItems().size() == 4);

    auto& autosave_turns = get_options().get_option("AUTOSAVE_TURNS");
    CHECK(autosave_turns.hasPrerequisite());
    CHECK(autosave_turns.getPrerequisite() == "AUTOSAVE");

    auto& skill_rust = get_options().get_option("SKILL_RUST");
    CHECK(skill_rust.getType() == "string_select");
    CHECK(skill_rust.getItems().size() == 5);

    auto& multithreading_enabled = get_options().get_option("MULTITHREADING_ENABLED");
    CHECK(multithreading_enabled.getType() == "bool");

    auto& thread_pool_workers = get_options().get_option("THREAD_POOL_WORKERS");
    CHECK(thread_pool_workers.hasPrerequisite());
    CHECK(thread_pool_workers.getPrerequisite() == "MULTITHREADING_ENABLED");

    auto& enable_nested_categories = get_options().get_option("ENABLE_NESTED_CATEGORIES");
    CHECK(enable_nested_categories.getType() == "bool");

    auto& fov_3d_z_range = get_options().get_option("SKEW_VISION_CACHE_SIZE");
    CHECK(fov_3d_z_range.getType() == "int");
#if defined(__ANDROID__)
    CHECK_THAT(fov_3d_z_range.getDefaultText(false), Catch::StartsWith("Default: 65536 "));
#else
    CHECK_THAT(fov_3d_z_range.getDefaultText(false), Catch::StartsWith("Default: 262144 "));
#endif

    auto& world_end = get_options().get_option("WORLD_END");
    CHECK(world_end.getType() == "string_select");
    CHECK(world_end.getPage() == "world_default");
}

TEST_CASE("jsonized_options_keep_existing_saved_values", "[options][json]") {
    auto& default_character_name = get_options().get_option("DEF_CHAR_NAME");
    auto& sound_enabled = get_options().get_option("SOUND_ENABLED");

    const auto original_default_character_name = default_character_name.getValue(true);
    const auto original_sound_enabled = sound_enabled.getValue(true);

    auto saved_options = std::stringstream();
    saved_options << R"([
      {"name":"DEF_CHAR_NAME","value":"Maribel Hearn"},
      {"name":"SOUND_ENABLED","value":"false"}
    ])";
    JsonIn saved_options_input(saved_options);
    get_options().deserialize(saved_options_input);

    CHECK(default_character_name.getValue(true) == "Maribel Hearn");
    CHECK(sound_enabled.getValue(true) == "false");

    default_character_name.setValue(original_default_character_name);
    sound_enabled.setValue(original_sound_enabled);
}

/// Sets SKILL_TRAINING_SPEED to 100, then loads the EXTERNAL_OPTION of Skills Through Kills (value
/// 0). Expects 100 before the load, 0 after the load, 100 in the saved options, and 100 after the
/// mod value is removed as on data unload. If the saved options get 0, the player loses the value
/// 100 in worlds without the mod.
TEST_CASE("keeps_player_option_value_when_mod_option_loads", "[options][json]") {
    auto loaded_mod_value = get_options().external_overrides.extract("SKILL_TRAINING_SPEED");
    auto& player_option = get_options().get_option("SKILL_TRAINING_SPEED");
    const auto original_value = player_option.getValue(true);
    player_option.setValue("100");
    CHECK(get_option<float>("SKILL_TRAINING_SPEED") == 100.0f);

    auto mod_json = std::istringstream(
        R"({"name":"SKILL_TRAINING_SPEED","stype":"float","value":0.0})");
    auto mod_input = JsonIn(mod_json);
    load_external_option(mod_input.get_object());
    CHECK(get_option<float>("SKILL_TRAINING_SPEED") == 0.0f);

    auto saved_options = std::ostringstream();
    auto saved_output = JsonOut(saved_options);
    get_options().serialize(saved_output);
    CHECK_THAT(saved_options.str(),
               Catch::Contains(R"("name":"SKILL_TRAINING_SPEED","value":"100.00")"));

    get_options().external_overrides.erase("SKILL_TRAINING_SPEED");
    CHECK(get_option<float>("SKILL_TRAINING_SPEED") == 100.0f);

    player_option.setValue(original_value);
    get_options().external_overrides.insert(std::move(loaded_mod_value));
}

/// Checks the default of the activity skip monster LOD tier option. Its tooltip names 1 as the
/// default and the global in src/cached_options.cpp starts at 1. The JSON default must be 1 and the
/// maximum 2.
TEST_CASE("activity_skip_monster_lod_gate_default_is_one", "[options][json]") {
    auto& gate = get_options().get_option("ACTIVITY_SKIP_MONSTER_LOD_GATE");
    CHECK_THAT(gate.getDefaultText(false), Catch::StartsWith("Default: 1 "));
    CHECK_THAT(gate.getDefaultText(false), Catch::Contains("Max: 2"));
}

/// Closes the world as a canceled character creation does, with core values such as
/// ALWAYS_SHOW_MANA loaded. Expects no EXTERNAL_OPTION value left for the main menu. If a value
/// stays from a Skills Through Kills world, the player cannot change Skill training speed there.
TEST_CASE("drops_external_option_values_when_world_closes", "[options][json]") {
    const auto loaded_values = get_options().external_overrides;
    REQUIRE_FALSE(loaded_values.empty());
    auto* const test_world = world_generator->active_world->info;
    world_generator->set_active_world(nullptr);
    CHECK(get_options().external_overrides.empty());

    world_generator->set_active_world(test_world);
    get_options().external_overrides = loaded_values;
}

/// Checks every EXTERNAL_OPTION that core data loads, for example ALWAYS_SHOW_MANA. Expects each
/// one on the "external_options" page. If core data has an entry with the name of a player option,
/// such as SKILL_TRAINING_SPEED, the player loses that setting in every world. Skips the check when
/// the suite runs with --mods, because mods such as Gunchair set player options on purpose.
TEST_CASE("puts_every_loaded_external_option_on_its_own_page", "[options][json]") {
    const auto& mods = world_generator->active_world->info->active_mod_order;
    if (std::ranges::any_of(mods, [](const mod_id& mod) {
            return !mod->core && mod.str() != "test_data";
        })) {
        return;
    }
    REQUIRE_FALSE(get_options().external_overrides.empty());
    for (const auto& [name, opt] : get_options().external_overrides) {
        INFO(name);
        CHECK(opt.getPage() == "external_options");
    }
}

/// Overrides MIN_MOVE_COST, an int EXTERNAL_OPTION from game_balance.jsonc, as a test does. Expects
/// the old value back afterwards. If the value comes back as 0, later tests run with a move cost
/// floor of 1 instead of 20.
TEST_CASE("override_option_restores_external_int_option", "[options][json]") {
    const auto before = get_option<int>("MIN_MOVE_COST");
    REQUIRE(before == 20);
    {
        const auto opt = override_option("MIN_MOVE_COST", "1");
        CHECK(get_option<int>("MIN_MOVE_COST") == 1);
    }
    CHECK(get_option<int>("MIN_MOVE_COST") == before);
}

TEST_CASE("options_info_default_fields_no_longer_saved_but_still_loaded", "[options][json]") {
    auto saved_options = std::ostringstream();
    {
        auto saved_output = JsonOut(saved_options);
        get_options().serialize(saved_output);
    }

    auto serialized = std::istringstream(saved_options.str());
    auto saved_input = JsonIn(serialized);
    saved_input.start_array();
    auto checked = 0;
    while (!saved_input.end_array()) {
        saved_input.start_object();
        auto keys = std::set<std::string>();
        while (!saved_input.end_object()) {
            keys.insert(saved_input.get_member_name());
            saved_input.skip_value();
        }
        CHECK(keys == std::set<std::string>{"name", "value"});
        checked++;
    }
    CHECK(checked > 0);

    auto& default_character_name = get_options().get_option("DEF_CHAR_NAME");
    const auto original_name = default_character_name.getValue(true);
    auto legacy_options = std::istringstream(R"([
      {"info":"Character name","default":"Urist","name":"DEF_CHAR_NAME","value":"Maribel Hearn"}
    ])");
    auto legacy_input = JsonIn(legacy_options);
    get_options().deserialize(legacy_input);
    CHECK(default_character_name.getValue(true) == "Maribel Hearn");
    default_character_name.setValue(original_name);
}

TEST_CASE("world_options_info_default_fields_no_longer_saved_but_still_loaded", "[options][json]") {
    auto world = WORLDINFO("test_worldoptions_metadata_" + get_pid_string());
    const auto remove_world = on_out_of_scope([&]() { remove_tree(world.folder_path()); });
    world.WORLD_OPTIONS["MONSTER_SPEED"].setValue(50);
    REQUIRE(world.save());
    const auto world_options_file = world.folder_path() + "/" + PATH_INFO::worldoptions();

    REQUIRE(read_from_file_json(
        world_options_file,
        [](JsonIn& jsin) {
            jsin.start_array();
            auto checked = 0;
            while (!jsin.end_array()) {
                jsin.start_object();
                auto keys = std::set<std::string>();
                while (!jsin.end_object()) {
                    keys.insert(jsin.get_member_name());
                    jsin.skip_value();
                }
                CHECK(keys == std::set<std::string>{"name", "value"});
                checked++;
            }
            CHECK(checked > 0);
        },
        false));

    const auto legacy = std::string(
        R"([{"info":"Monster speed","default":"100%","name":"MONSTER_SPEED","value":"50%"}])");
    REQUIRE(write_to_file(
        world_options_file, [&legacy](std::ostream& fout) { fout << legacy; }, nullptr));
    REQUIRE(world.load_options());
    CHECK(world.WORLD_OPTIONS["MONSTER_SPEED"].getValue(true) == "50%");
}
