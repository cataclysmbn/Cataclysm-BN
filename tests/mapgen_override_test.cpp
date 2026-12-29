#include "catch/catch.hpp"
#include "json.h"
#include "mapgen/mapgen.h"

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

namespace {

using sources = std::vector<std::string>;

/// Loads one "mapgen" object the way the data loader does while it reads the mod `src`.
auto load_from_mod(const std::string& src, const std::string& json) -> void {
    auto stream = std::istringstream(json);
    auto jsin = JsonIn(stream, "mapgen_override_test");
    load_mapgen(jsin.get_object(), src);
}

auto om_terrain_sources(const std::string& id) -> sources {
    return get_mapgen_sources(mapgen_id_kind::om_terrain, id);
}

} // namespace

/// Checks which mapgen definitions stay candidates for an overmap terrain. Mods must still add
/// variants by default, and "override" must drop only what other mods defined before. The test
/// loads definitions as if they came from several mods and reads back who is registered.
TEST_CASE("mapgen_override_om_terrain", "[mapgen][mod]") {
    SECTION("without override every definition is a candidate") {
        const auto def = R"({ "method": "builtin", "name": "null", "om_terrain": "ovr_plain" })";
        load_from_mod("core", def);
        load_from_mod("mod_a", def);
        CHECK(om_terrain_sources("ovr_plain") == sources{"core", "mod_a"});
    }

    SECTION("override keeps variants of the same mod and allows later mods to add more") {
        const auto def = R"({ "method": "builtin", "name": "null", "om_terrain": "ovr_one" })";
        const auto override_def =
            R"({ "method": "builtin", "name": "null", "om_terrain": "ovr_one", "override": true })";
        load_from_mod("core", def);
        load_from_mod("mod_a", def);
        load_from_mod("mod_b", override_def);
        load_from_mod("mod_b", override_def);
        CHECK(om_terrain_sources("ovr_one") == sources{"mod_b", "mod_b"});
        load_from_mod("mod_c", def);
        CHECK(om_terrain_sources("ovr_one") == sources{"mod_b", "mod_b", "mod_c"});
    }

    SECTION("override applies to every listed id and to no other") {
        for (const auto* const id : {"ovr_l1", "ovr_l2", "ovr_g1", "ovr_g2", "ovr_other"}) {
            load_from_mod(
                "core",
                std::string(R"({ "method": "builtin", "name": "null", "om_terrain": ")") + id
                    + R"(" })");
        }
        load_from_mod("mod_a", R"({ "method": "builtin", "name": "null", "override": true,
                                    "om_terrain": [ "ovr_l1", "ovr_l2" ] })");
        load_from_mod("mod_a", R"({ "method": "builtin", "name": "null", "override": true,
                                    "om_terrain": [ [ "ovr_g1" ], [ "ovr_g2" ] ] })");
        CHECK(om_terrain_sources("ovr_l1") == sources{"mod_a"});
        CHECK(om_terrain_sources("ovr_l2") == sources{"mod_a"});
        CHECK(om_terrain_sources("ovr_g1") == sources{"mod_a"});
        CHECK(om_terrain_sources("ovr_g2") == sources{"mod_a"});
        CHECK(om_terrain_sources("ovr_other") == sources{"core"});
    }
}

/// Some terrains also have a C++ mapgen, which is registered each time the overmap terrain is
/// defined. A mod that redefines the terrain after an override must not bring it back.
TEST_CASE("mapgen_override_keeps_hardcoded_mapgen_out", "[mapgen][mod]") {
    register_mapgen_function("crater");
    REQUIRE_FALSE(om_terrain_sources("crater").empty());
    load_from_mod("mod_a", R"({ "method": "builtin", "name": "null", "om_terrain": "crater",
                                "override": true })");
    register_mapgen_function("crater");
    CHECK(om_terrain_sources("crater") == sources{"mod_a"});
}

/// Nested and update mapgen live in their own registries, so each needs the same rule. This loads
/// a core and a mod variant, then an override, and reads back who is registered.
TEST_CASE("mapgen_override_nested_and_update", "[mapgen][mod]") {
    const auto [kind, key] = GENERATE(table<mapgen_id_kind, std::string>(
        {{mapgen_id_kind::nested, "nested_mapgen_id"},
         {mapgen_id_kind::update, "update_mapgen_id"}}));
    CAPTURE(key);
    const auto id = "ovr_" + key;
    const auto def = R"({ "method": "json", "object": {}, ")" + key + R"(": ")" + id + R"(" })";
    const auto override_def =
        R"({ "method": "json", "object": {}, "override": true, ")" + key + R"(": ")" + id
        + R"(" })";
    load_from_mod("core", def);
    load_from_mod("mod_a", def);
    REQUIRE(get_mapgen_sources(kind, id) == sources{"core", "mod_a"});
    load_from_mod("mod_b", override_def);
    load_from_mod("mod_b", override_def);
    CHECK(get_mapgen_sources(kind, id) == sources{"mod_b", "mod_b"});
}

/// An override that is itself turned off would leave the terrain without any mapgen. The loader
/// must reject it and keep the existing definition.
TEST_CASE("mapgen_override_rejects_disabled_definition", "[mapgen][mod]") {
    load_from_mod("core", R"({ "method": "builtin", "name": "null", "om_terrain": "ovr_off" })");
    const auto* const off = GENERATE(R"("weight": 0)", R"("disabled": true)");
    CAPTURE(off);
    CHECK_THROWS_AS(
        load_from_mod("mod_a", std::string(R"({ "method": "builtin", "name": "null",
                      "om_terrain": "ovr_off", "override": true, )")
                                   + off + " }"),
        JsonError);
    CHECK_FALSE(std::ranges::contains(om_terrain_sources("ovr_off"), "mod_a"));
}
