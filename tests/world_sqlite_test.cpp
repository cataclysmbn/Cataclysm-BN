#include "avatar.h"
#include "cata_utility.h"
#include "catacharset.h"
#include "catch/catch.hpp"
#include "coordinates.h"
#include "debug_log_capture.h"
#include "filesystem.h"
#include "game.h"
#include "init.h"
#include "map/mapbuffer.h"
#include "map/mapbuffer_registry.h"
#include "map/submap.h"
#include "sqlite3.h"
#include "sqlite_file_prefix.h"
#include "thread_pool.h"
#include "world.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <istream>
#include <iterator>
#include <memory>
#include <ostream>
#include <random>
#include <ranges>
#include <stdexcept>
#include <string>

namespace {

auto concurrent_test_omt(const int index) -> tripoint_abs_omt {
    return {10000 + index, 20000 + index, 0};
}

const auto dimension_save_omt = tripoint_abs_omt(31000, 32000, 0);
const auto dimension_save_om = point_abs_om(33000, 34000);
const auto dimension_save_mmr = tripoint_abs_mmr::zero();

auto write_empty_json(std::ostream& out) -> void { out << "[]"; }

auto read_empty_json(JsonIn& jsin) -> void {
    jsin.start_array();
    jsin.end_array();
}

auto write_text(std::ostream& out) -> void { out << "data"; }

auto read_text(std::istream& in) -> void {
    auto value = std::string{};
    in >> value;
}

auto dimension_data_file(const std::string& dim_id) -> std::string {
    return "dimension_data_" + dim_id + ".gsav";
}

auto assure_legacy_dimension_dirs(world& w, const std::string& dim_id) -> void {
    const auto segment_addr = project_to<coords::seg>(dimension_save_omt);
    const auto segment_dir =
        "dimensions/" + dim_id + "/maps/" + std::to_string(segment_addr.x()) + "."
        + std::to_string(segment_addr.y()) + "." + std::to_string(segment_addr.z());
    const auto save_id = base64_encode(g->u.get_save_id());

    REQUIRE(w.assure_dir_exist("dimensions"));
    REQUIRE(w.assure_dir_exist("dimensions/" + dim_id));
    REQUIRE(w.assure_dir_exist("dimensions/" + dim_id + "/maps"));
    REQUIRE(w.assure_dir_exist(segment_dir));
    REQUIRE(w.assure_dir_exist(save_id + "dimensions"));
    REQUIRE(w.assure_dir_exist(save_id + "dimensions/" + dim_id));
    REQUIRE(w.assure_dir_exist(save_id + ".mm1"));
    REQUIRE(w.assure_dir_exist(save_id + ".mm1/dimensions"));
    REQUIRE(w.assure_dir_exist(save_id + ".mm1/dimensions/" + dim_id));
}

auto write_player_dimension_records(world& w, const std::string& dim_id) -> void {
    REQUIRE(w.write_overmap_player_visibility(dim_id, dimension_save_om, write_text));
    REQUIRE(w.write_player_mm_omt(dim_id, dimension_save_mmr, write_empty_json));
}

auto write_dimension_save_records(world& w, const std::string& dim_id) -> void {
    if (w.info->world_save_format == save_format::V1) { assure_legacy_dimension_dirs(w, dim_id); }
    REQUIRE(w.write_map_omt(dim_id, dimension_save_omt, write_empty_json));
    REQUIRE(w.write_overmap(dim_id, dimension_save_om, write_text));
    write_player_dimension_records(w, dim_id);
    REQUIRE(w.write_to_file(dimension_data_file(dim_id), write_empty_json));
}

auto check_player_dimension_records(world& w, const std::string& dim_id, bool expected) -> void {
    CAPTURE(dim_id, expected);
    CHECK(w.read_overmap_player_visibility(dim_id, dimension_save_om, read_text) == expected);
    CHECK(w.read_player_mm_omt(dim_id, dimension_save_mmr, read_empty_json) == expected);
}

auto check_dimension_save_records(world& w, const std::string& dim_id, bool expected) -> void {
    CAPTURE(dim_id, expected);
    CHECK(w.read_map_omt(dim_id, dimension_save_omt, read_empty_json) == expected);
    CHECK(w.read_overmap(dim_id, dimension_save_om, read_text) == expected);
    check_player_dimension_records(w, dim_id, expected);
    CHECK(w.file_exist(dimension_data_file(dim_id)) == expected);
}

/// Write 16 KiB of random letters so that each record uses several database pages after
/// compression.
auto write_noise(std::ostream& out) -> void {
    static auto engine = std::mt19937{42};
    std::ranges::generate_n(std::ostream_iterator<char>(out), 16384, [] {
        return static_cast<char>('a' + engine() % 26);
    });
}

/// Run the statements in `sql` on the database at `path` and return the first column of the
/// last row they return, or -1.
auto sqlite_exec(const std::string& path, const std::string& sql) -> int {
    auto* db = static_cast<sqlite3*>(nullptr);
    REQUIRE(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
    auto value = -1;
    for (auto* tail = sql.c_str(); *tail != '\0';) {
        auto* stmt = static_cast<sqlite3_stmt*>(nullptr);
        REQUIRE(sqlite3_prepare_v2(db, tail, -1, &stmt, &tail) == SQLITE_OK);
        while (sqlite3_step(stmt) == SQLITE_ROW) { value = sqlite3_column_int(stmt, 0); }
        sqlite3_finalize(stmt);
    }
    sqlite3_close(db);
    return value;
}

} // namespace

TEST_CASE("sqlite map database accepts concurrent map writes", "[world][sqlite]") {
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);
    REQUIRE(w->info->world_save_format == save_format::V2_COMPRESSED_SQLITE3);

    static constexpr auto write_count = 64;
    const auto dim_id = "sqlite_concurrent_" + get_pid_string();

    parallel_for(0, write_count, [&](const auto i) {
        const auto omt_addr = concurrent_test_omt(i);
        if (!w->write_map_omt(dim_id, omt_addr, [](std::ostream& out) { out << "[]"; })) {
            throw std::runtime_error("failed to write sqlite map omt");
        }
    });

    const auto all_written =
        std::ranges::all_of(std::views::iota(0, write_count), [&](const auto i) {
            const auto omt_addr = concurrent_test_omt(i);
            return w->read_map_omt(dim_id, omt_addr, [](JsonIn& jsin) {
                jsin.start_array();
                jsin.end_array();
            });
        });
    CHECK(all_written);
}

TEST_CASE("sqlite save rollback preserves resident and evicted map data", "[world][sqlite]") {
    const auto evicted = GENERATE(false, true);
    CAPTURE(evicted);
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);
    REQUIRE(w->info->world_save_format == save_format::V2_COMPRESSED_SQLITE3);
    const auto dim = dimension_id("sqlite_save_rollback_" + get_pid_string());
    const auto cleanup = on_out_of_scope([&]() {
        w->rollback_save_tx();
        MAPBUFFER_REGISTRY.unload_dimension(dim);
        CHECK(w->delete_dimension_data(dim.str()));
    });
    const auto restore_mapgen = restore_on_out_of_scope<bool>(disable_mapgen);
    disable_mapgen = false;
    auto& buffer = MAPBUFFER_REGISTRY.get(dim);
    const auto base = project_to<coords::sm>(dimension_save_omt);
    for (const auto offset : {point_zero, point_east, point_south, point_south_east}) {
        const auto pos = base + offset;
        auto sm = std::make_unique<submap>(pos, dim);
        sm->set_all_ter(ter_id("t_floor"));
        sm->set_ter(point_sm_ms::zero(), ter_id("t_rock"));
        REQUIRE(buffer.add_submap(pos, sm));
    }
    if (evicted) { buffer.unload_omt(dimension_save_omt); }
    REQUIRE_FALSE(w->has_dimension_data(dim.str()));
    w->start_save_tx();
    buffer.save(false, false, false);
    w->rollback_save_tx();
    CHECK_FALSE(w->is_save_tx_active());
    CHECK_FALSE(w->has_dimension_data(dim.str()));

    w->start_save_tx();
    buffer.save(false, false, false);
    w->commit_save_tx();
    REQUIRE(w->has_dimension_data(dim.str()));
    buffer.clear();
    buffer.preload_omt(dimension_save_omt);
    buffer.drain_pending_submap_destroy();
    const auto* restored = buffer.lookup_submap_in_memory(base);
    REQUIRE(restored != nullptr);
    CHECK(restored->get_ter(point_sm_ms::zero()) == ter_id("t_rock"));
    CHECK(restored->get_ter(point_sm_ms(1, 1)) == ter_id("t_floor"));
}

TEST_CASE(
    "sqlite player connections opened during saves participate in rollback", "[world][sqlite]") {
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);
    REQUIRE(w->info->world_save_format == save_format::V2_COMPRESSED_SQLITE3);
    const auto dim = "sqlite_player_rollback_" + get_pid_string();
    const auto cleanup = on_out_of_scope([&]() {
        w->rollback_save_tx();
        CHECK(w->delete_dimension_data(dim));
    });
    w->release_player_db();
    w->start_save_tx();
    REQUIRE(w->write_player_mm_omt(dim, dimension_save_mmr, write_empty_json));
    w->rollback_save_tx();
    CHECK_FALSE(w->is_save_tx_active());
    CHECK_FALSE(w->read_player_mm_omt(dim, dimension_save_mmr, read_empty_json));
    w->start_save_tx();
    REQUIRE(w->write_player_mm_omt(dim, dimension_save_mmr, write_empty_json));
    w->commit_save_tx();
    CHECK(w->read_player_mm_omt(dim, dimension_save_mmr, read_empty_json));
}

/// Looks up an OMT that is not on disk, then saves the OMT. Expects the next lookup to read the
/// saved OMT from disk. Also looks up the OMT between save() and the commit, as an on_game_save
/// Lua hook can. That lookup misses the uncommitted OMT. The lookup after the commit must find it.
TEST_CASE("finds a saved OMT after an earlier lookup missed it", "[world][sqlite]") {
    const auto evicted = GENERATE(false, true);
    CAPTURE(evicted);
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);
    const auto dim = dimension_id("missing_omt_cache_" + get_pid_string());
    const auto cleanup = on_out_of_scope([&]() {
        MAPBUFFER_REGISTRY.unload_dimension(dim);
        CHECK(w->delete_dimension_data(dim.str()));
    });
    const auto restore_mapgen = restore_on_out_of_scope<bool>(disable_mapgen);
    disable_mapgen = false;
    auto& buffer = MAPBUFFER_REGISTRY.get(dim);
    const auto base = project_to<coords::sm>(dimension_save_omt);
    REQUIRE(buffer.lookup_submap(base) == nullptr);

    for (const auto offset : {point_zero, point_east, point_south, point_south_east}) {
        auto sm = std::make_unique<submap>(base + offset, dim);
        sm->set_all_ter(ter_id("t_floor"));
        sm->set_ter(point_sm_ms::zero(), ter_id("t_rock"));
        REQUIRE(buffer.add_submap(base + offset, sm));
    }
    if (evicted) { buffer.unload_omt(dimension_save_omt); }
    w->start_save_tx();
    buffer.save(false, false, false);
    buffer.lookup_submap(base);
    w->commit_save_tx();
    if (!evicted) { buffer.unload_omt(dimension_save_omt, false); }
    REQUIRE(buffer.lookup_submap_in_memory(base) == nullptr);

    const auto* restored = buffer.lookup_submap(base);
    REQUIRE(restored != nullptr);
    CHECK(restored->get_ter(point_sm_ms::zero()) == ter_id("t_rock"));
}

TEST_CASE("sqlite partial save commits release transactions for retry", "[world][sqlite]") {
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);
    REQUIRE(w->info->world_save_format == save_format::V2_COMPRESSED_SQLITE3);
    const auto dim = "sqlite_partial_commit_" + get_pid_string();
    auto* reader = static_cast<sqlite3*>(nullptr);
    const auto cleanup = on_out_of_scope([&]() {
        sqlite3_close(reader);
        w->rollback_save_tx();
        CHECK(w->delete_dimension_data(dim));
    });
    CHECK_FALSE(w->read_player_mm_omt(dim, dimension_save_mmr, read_empty_json));
    const auto player_db_path =
        w->info->folder_path() + "/" + base64_encode(get_avatar().get_save_id()) + ".sqlite3";
    REQUIRE(sqlite3_open(player_db_path.c_str(), &reader) == SQLITE_OK);
    // A held reader allows writes but deterministically prevents the player's COMMIT.
    REQUIRE(sqlite3_exec(reader, "BEGIN; SELECT * FROM files;", nullptr, nullptr, nullptr)
            == SQLITE_OK);
    w->start_save_tx();
    REQUIRE(w->write_map_omt(dim, dimension_save_omt, write_empty_json));
    REQUIRE(w->write_player_mm_omt(dim, dimension_save_mmr, write_empty_json));
    const auto errors = capture_debug_errors_during([&]() {
        REQUIRE_THROWS_AS(w->commit_save_tx(), std::runtime_error);
    });
    CHECK(errors == "Failed to execute sqlite statement: database is locked\n");
    CHECK_FALSE(w->is_save_tx_active());
    // Separate databases are not an atomic unit: the map commit is already durable.
    CHECK(w->read_map_omt(dim, dimension_save_omt, read_empty_json));
    CHECK_FALSE(w->read_player_mm_omt(dim, dimension_save_mmr, read_empty_json));
    REQUIRE(sqlite3_exec(reader, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    w->start_save_tx();
    REQUIRE(w->write_map_omt(dim, dimension_save_omt, write_empty_json));
    REQUIRE(w->write_player_mm_omt(dim, dimension_save_mmr, write_empty_json));
    w->commit_save_tx();
    CHECK(w->read_player_mm_omt(dim, dimension_save_mmr, read_empty_json));
}

/// Checks that an overmap write does not commit when another write fails during it and SQLite
/// rolls back the save transaction. SQLite does this itself on errors such as SQLITE_FULL. Here a
/// trigger with RAISE(ROLLBACK) fails a map or map memory write inside the overmap writer
/// callback. After the save rolls back, the overmap record must not exist.
TEST_CASE("discards save writes after sqlite rolls back the transaction", "[world][sqlite]") {
    const auto player_db = GENERATE(false, true);
    CAPTURE(player_db);
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);
    REQUIRE(w->info->world_save_format == save_format::V2_COMPRESSED_SQLITE3);
    const auto dim = "sqlite_rolled_back_" + get_pid_string();
    auto* db = static_cast<sqlite3*>(nullptr);
    const auto cleanup = on_out_of_scope([&]() {
        sqlite3_exec(db, "DROP TRIGGER IF EXISTS fail_save_write", nullptr, nullptr, nullptr);
        sqlite3_close(db);
        w->rollback_save_tx();
        CHECK(w->delete_dimension_data(dim));
    });
    // Opens the player database before the trigger is added to it.
    CHECK_FALSE(w->read_player_mm_omt(dim, dimension_save_mmr, read_empty_json));
    const auto db_name = player_db ? base64_encode(get_avatar().get_save_id()) : "map";
    REQUIRE(sqlite3_open((w->info->folder_path() + "/" + db_name + ".sqlite3").c_str(), &db)
            == SQLITE_OK);
    REQUIRE(
        sqlite3_exec(
            db,
            "CREATE TRIGGER fail_save_write BEFORE INSERT ON files "
            "WHEN NEW.path LIKE '%.map' OR NEW.path LIKE '%.mmr' "
            "BEGIN SELECT RAISE(ROLLBACK, 'forced save failure'); END;",
            nullptr, nullptr, nullptr)
        == SQLITE_OK);
    // Fail a write inside the overmap writer callback, as a parallel write would.
    const auto write_after_failure = [&](std::ostream& out) {
        if (player_db) {
            CHECK_THROWS(w->write_player_mm_omt(dim, dimension_save_mmr, write_empty_json));
        } else {
            CHECK_THROWS(w->write_map_omt(dim, dimension_save_omt, write_empty_json));
        }
        write_text(out);
    };
    w->start_save_tx();
    const auto errors = capture_debug_errors_during([&]() {
        try {
            if (player_db) {
                w->write_overmap_player_visibility(dim, dimension_save_om, write_after_failure);
            } else {
                w->write_overmap(dim, dimension_save_om, write_after_failure);
            }
        } catch (const std::runtime_error&) {}
    });
    CHECK(errors == "Failed to execute query: forced save failure\n\n");
    w->rollback_save_tx();
    if (player_db) {
        CHECK_FALSE(w->read_overmap_player_visibility(dim, dimension_save_om, read_text));
    } else {
        CHECK_FALSE(w->read_overmap(dim, dimension_save_om, read_text));
    }
}

TEST_CASE("dimension prefix queries report SQLite errors", "[world][sqlite]") {
    const auto operation = GENERATE(as<std::string>{}, "prepare", "bind", "read", "delete");
    auto* db = static_cast<sqlite3*>(nullptr);
    const auto cleanup = on_out_of_scope([&]() { sqlite3_close(db); });
    REQUIRE(sqlite3_open(":memory:", &db) == SQLITE_OK);
    const auto* sql =
        operation == "prepare" ? "CREATE TABLE unrelated(path TEXT)"
        : operation == "read"
            ? "CREATE VIEW files AS SELECT abs(-9223372036854775808) AS path"
            : "CREATE TABLE files(path TEXT);"
              "INSERT INTO files VALUES('dimensions/query_error/record');"
              "CREATE TRIGGER reject_delete BEFORE DELETE ON files "
              "BEGIN SELECT RAISE(ABORT, 'forced deletion failure'); END;";
    REQUIRE(sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK);
    auto prefix = std::string("dimensions/query_error/");
    if (operation == "bind") {
        sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 8);
        prefix.append(sqlite3_limit(db, SQLITE_LIMIT_LENGTH, -1), 'x');
    }
    CAPTURE(operation);
    const auto result = query_sqlite_file_prefix(
        db, prefix,
        operation == "delete" ? sqlite_prefix_operation::erase : sqlite_prefix_operation::exists);
    REQUIRE_FALSE(result.has_value());
    const auto* expected_error =
        operation == "prepare" ? "no such table: files"
        : operation == "bind"  ? "Failed to bind parameter"
        : operation == "read"
            ? "integer overflow"
            : "forced deletion failure";
    CHECK(result.error().find(expected_error) != std::string::npos);
    CHECK(sqlite3_next_stmt(db, nullptr) == nullptr);
    CHECK(sqlite3_exec(db, "SELECT 1", nullptr, nullptr, nullptr) == SQLITE_OK);
}

TEST_CASE("dimension prefix queries preserve literal prefix boundaries", "[world][sqlite]") {
    auto* db = static_cast<sqlite3*>(nullptr);
    const auto cleanup = on_out_of_scope([&]() { sqlite3_close(db); });
    REQUIRE(sqlite3_open(":memory:", &db) == SQLITE_OK);
    REQUIRE(
        sqlite3_exec(
            db,
            "CREATE TABLE files(path TEXT PRIMARY KEY);"
            "INSERT INTO files VALUES('dimensions/pocket_1%/map'), ('dimensions/pocket_1%/seen'),"
            "('dimensions/pocket_1%_extra/map'), ('dimensions/pocketX1other/map');",
            nullptr, nullptr, nullptr)
        == SQLITE_OK);
    const auto exists = sqlite_prefix_operation::exists;
    CHECK(query_sqlite_file_prefix(db, "dimensions/pocket_1%/", exists) == SQLITE_ROW);
    CHECK(query_sqlite_file_prefix(db, "dimensions/pocket_1%/", sqlite_prefix_operation::erase)
          == SQLITE_DONE);
    CHECK(sqlite3_changes(db) == 2);
    CHECK(query_sqlite_file_prefix(db, "dimensions/pocket_1%/", exists) == SQLITE_DONE);
    CHECK(query_sqlite_file_prefix(db, "dimensions/pocket_1%_extra/", exists) == SQLITE_ROW);
    CHECK(query_sqlite_file_prefix(db, "dimensions/pocketX1other/", exists) == SQLITE_ROW);
    CHECK(query_sqlite_file_prefix(db, "", exists) == SQLITE_ROW);
    CHECK(sqlite3_next_stmt(db, nullptr) == nullptr);
}

TEST_CASE("delete_dimension_data rejects unsafe dimension ids", "[world]") {
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);

    CHECK_FALSE(w->delete_dimension_data(""));
    CHECK_FALSE(w->delete_dimension_data("."));
    CHECK_FALSE(w->delete_dimension_data(".."));
    CHECK_FALSE(w->delete_dimension_data("lua/test"));
    CHECK_FALSE(w->delete_dimension_data("lua\\test"));
    CHECK_FALSE(w->delete_dimension_data(std::string("lua") + '\0' + "test"));
}

TEST_CASE("delete_dimension_data removes sqlite dimension save data", "[world][sqlite]") {
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);
    REQUIRE(w->info->world_save_format == save_format::V2_COMPRESSED_SQLITE3);
    const auto dim_id = "sqlite_delete_dimension_" + get_pid_string();
    const auto sibling_dim_id = dim_id + "_extra";
    const auto original_save_id = g->u.get_save_id();
    const auto other_save_id = "sqlite_dimension_other_player_" + get_pid_string();
    const auto original_world_saves = w->info->world_saves;
    const auto other_db_path =
        w->info->folder_path() + "/" + base64_encode(other_save_id) + ".sqlite3";
    const auto restore_player = on_out_of_scope([&]() {
        w->release_player_db();
        g->u.set_save_id(original_save_id);
        w->info->world_saves = original_world_saves;
        if (file_exist(other_db_path)) { remove_file(other_db_path); }
    });
    w->info->add_save(save_t::from_save_id(original_save_id));
    w->info->add_save(save_t::from_save_id(other_save_id));

    write_dimension_save_records(*w, dim_id);
    write_dimension_save_records(*w, sibling_dim_id);
    check_dimension_save_records(*w, dim_id, true);
    check_dimension_save_records(*w, sibling_dim_id, true);

    w->release_player_db();
    g->u.set_save_id(other_save_id);
    write_player_dimension_records(*w, dim_id);
    write_player_dimension_records(*w, sibling_dim_id);
    check_player_dimension_records(*w, dim_id, true);
    check_player_dimension_records(*w, sibling_dim_id, true);

    w->release_player_db();
    g->u.set_save_id(original_save_id);
    CHECK(w->has_dimension_data(dim_id));
    REQUIRE(w->delete_dimension_data(dim_id));
    check_dimension_save_records(*w, dim_id, false);
    check_dimension_save_records(*w, sibling_dim_id, true);

    w->release_player_db();
    g->u.set_save_id(other_save_id);
    check_player_dimension_records(*w, dim_id, false);
    check_player_dimension_records(*w, sibling_dim_id, true);

    w->release_player_db();
    g->u.set_save_id(original_save_id);
    REQUIRE(w->delete_dimension_data(sibling_dim_id));
}

/// Checks that delete_dimension_data leaves no free pages in the sqlite files.
/// SQLite keeps the pages of deleted rows in the file until a vacuum runs.
/// The test writes 64 records of 16 KiB to the map database and to a player database
/// made without auto_vacuum, as older builds made it. The world runs one VACUUM on that player
/// database when it opens it. The test deletes the dimension once inside a save transaction and
/// expects the records to be gone. Then it deletes the dimension again outside the transaction
/// and expects freelist_count 0 in both files, auto_vacuum 2 in the player database, and an empty
/// map WAL file.
TEST_CASE("delete_dimension_data returns freed sqlite pages", "[world][sqlite]") {
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);
    REQUIRE(w->info->world_save_format == save_format::V2_COMPRESSED_SQLITE3);
    const auto dim_id = "sqlite_reclaim_dimension_" + get_pid_string();
    const auto original_save_id = g->u.get_save_id();
    const auto other_save_id = "sqlite_reclaim_other_player_" + get_pid_string();
    const auto original_world_saves = w->info->world_saves;
    const auto map_db_path = w->info->folder_path() + "/map.sqlite3";
    const auto other_db_path =
        w->info->folder_path() + "/" + base64_encode(other_save_id) + ".sqlite3";
    const auto restore_player = on_out_of_scope([&]() {
        w->rollback_save_tx();
        w->release_player_db();
        g->u.set_save_id(original_save_id);
        w->info->world_saves = original_world_saves;
        if (file_exist(other_db_path)) { remove_file(other_db_path); }
    });
    w->info->add_save(save_t::from_save_id(other_save_id));

    sqlite_exec(
        other_db_path,
        "CREATE TABLE files (path TEXT PRIMARY KEY NOT NULL, "
        "parent TEXT NOT NULL, compression TEXT, data BLOB NOT NULL)");
    REQUIRE(sqlite_exec(other_db_path, "PRAGMA auto_vacuum") == 0);

    for (auto i = 0; i < 64; ++i) {
        REQUIRE(w->write_map_omt(dim_id, concurrent_test_omt(i), write_noise));
    }
    w->release_player_db();
    g->u.set_save_id(other_save_id);
    for (auto i = 0; i < 64; ++i) {
        REQUIRE(w->write_overmap_player_visibility(dim_id, point_abs_om(i, 0), write_noise));
    }

    w->start_save_tx();
    REQUIRE(w->delete_dimension_data(dim_id));
    w->commit_save_tx();
    CHECK_FALSE(w->read_map_omt(dim_id, concurrent_test_omt(0), read_empty_json));
    CHECK_FALSE(w->read_overmap_player_visibility(dim_id, point_abs_om(0, 0), read_text));
    w->release_player_db();
    g->u.set_save_id(original_save_id);

    REQUIRE(w->delete_dimension_data(dim_id));
    CHECK(std::filesystem::file_size(map_db_path + "-wal") == 0);
    CHECK(sqlite_exec(map_db_path, "PRAGMA freelist_count") == 0);
    CHECK(sqlite_exec(other_db_path, "PRAGMA freelist_count") == 0);
    CHECK(sqlite_exec(other_db_path, "PRAGMA auto_vacuum") == 2);
}

/// Checks that loading a world compacts a map database made by older builds.
/// Older builds made map.sqlite3 without auto_vacuum, so deleted rows left free pages in the file.
/// The world runs one VACUUM when it opens such a database. A dimension delete does not run it,
/// because VACUUM rewrites the whole file. The test makes a WAL map database with 64 deleted
/// records of 16 KiB, opens a world on it, and expects auto_vacuum 2, freelist_count 0 and an
/// empty WAL file.
TEST_CASE("loading a world compacts a legacy sqlite map database", "[world][sqlite]") {
    auto info = WORLDINFO();
    info.world_name = "sqlite_legacy_map_" + get_pid_string();
    const auto map_db_path = info.folder_path() + "/map.sqlite3";
    const auto remove_world = on_out_of_scope([&]() { remove_tree(info.folder_path()); });
    REQUIRE(assure_dir_exist(info.folder_path()));
    sqlite_exec(
        map_db_path,
        "PRAGMA journal_mode=WAL; CREATE TABLE files (path TEXT PRIMARY KEY NOT NULL, "
        "parent TEXT NOT NULL, compression TEXT, data BLOB NOT NULL); "
        "WITH RECURSIVE n(i) AS (SELECT 0 UNION ALL SELECT i + 1 FROM n WHERE i < 63) "
        "INSERT INTO files SELECT 'f' || i, '', NULL, randomblob(16384) FROM n; "
        "DELETE FROM files");
    REQUIRE(sqlite_exec(map_db_path, "PRAGMA auto_vacuum") == 0);
    REQUIRE(sqlite_exec(map_db_path, "PRAGMA freelist_count") > 0);

    const auto loaded = world(&info);
    CHECK(std::filesystem::file_size(map_db_path + "-wal") == 0);
    CHECK(sqlite_exec(map_db_path, "PRAGMA freelist_count") == 0);
    CHECK(sqlite_exec(map_db_path, "PRAGMA auto_vacuum") == 2);
}

TEST_CASE("delete_dimension_data removes legacy dimension save data", "[world]") {
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);
    const auto original_format = w->info->world_save_format;
    const auto restore_format = on_out_of_scope([&]() {
        w->info->world_save_format = original_format;
    });
    w->info->world_save_format = save_format::V1;
    const auto dim_id = "legacy_delete_dimension_" + get_pid_string();
    const auto sibling_dim_id = dim_id + "_extra";

    write_dimension_save_records(*w, dim_id);
    write_dimension_save_records(*w, sibling_dim_id);
    check_dimension_save_records(*w, dim_id, true);
    check_dimension_save_records(*w, sibling_dim_id, true);

    CHECK(w->has_dimension_data(dim_id));
    REQUIRE(w->delete_dimension_data(dim_id));
    check_dimension_save_records(*w, dim_id, false);
    check_dimension_save_records(*w, sibling_dim_id, true);
    REQUIRE(w->delete_dimension_data(sibling_dim_id));
}

TEST_CASE("sqlite map database accepts concurrent map reads", "[world][sqlite]") {
    auto* const w = g->get_active_world();
    REQUIRE(w != nullptr);
    REQUIRE(w->info->world_save_format == save_format::V2_COMPRESSED_SQLITE3);

    static constexpr auto read_count = 64;
    const auto dim_id = "sqlite_concurrent_reads_" + get_pid_string();

    std::ranges::for_each(std::views::iota(0, read_count), [&](const auto i) {
        const auto omt_addr = concurrent_test_omt(i + read_count);
        REQUIRE(w->write_map_omt(dim_id, omt_addr, [](std::ostream& out) { out << "[]"; }));
    });

    auto all_read = std::atomic_bool{true};
    const auto read_empty_array = [](JsonIn& jsin) {
        jsin.start_array();
        jsin.end_array();
    };
    parallel_for(0, read_count, [&](const auto i) {
        const auto omt_addr = concurrent_test_omt(i + read_count);
        if (!w->read_map_omt(dim_id, omt_addr, read_empty_array)) {
            all_read.store(false, std::memory_order_relaxed);
        }
    });

    CHECK(all_read.load(std::memory_order_relaxed));
}

TEST_CASE("sqlite_read_that_throws_does_not_hide_later_writes", "[world][sqlite]") {
    auto* const w = g->get_active_world();
    REQUIRE(w->info->world_save_format == save_format::V2_COMPRESSED_SQLITE3);
    const auto dim_id = "sqlite_failed_read_" + get_pid_string();
    const auto write = [&](const std::string& text) {
        return w->write_overmap(dim_id, dimension_save_om, [&](std::ostream& out) { out << text; });
    };

    REQUIRE(write("old"));
    CHECK_THROWS(w->read_overmap(dim_id, dimension_save_om, [](std::istream&) {
        throw std::runtime_error("bad save data");
    }));
    REQUIRE(write("new"));

    auto value = std::string{};
    REQUIRE(w->read_overmap(dim_id, dimension_save_om, [&](std::istream& in) { in >> value; }));
    CHECK(value == "new");
}
