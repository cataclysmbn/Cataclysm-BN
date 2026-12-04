#pragma once

#include "math/coordinates.h"
#include "utils/fstream_utils.h"
#include "utils/json.h"
#include "utils/options.h"
#include "utils/type_id.h"

#include <functional>
#include <memory>
#include <string>

class avatar;
class sqlite_map_db;
struct sqlite3;

class save_t {
private:
    std::string name;

    save_t(const std::string& name);

public:
    auto decoded_name() const -> std::string;
    auto base_path() const -> std::string;

    static auto from_save_id(const std::string& save_id) -> save_t;
    static auto from_base_path(const std::string& base_path) -> save_t;

    auto operator==(const save_t& rhs) const -> bool { return name == rhs.name; }
    auto operator!=(const save_t& rhs) const -> bool { return !operator==(rhs); }
    save_t(const save_t&) = default;
    auto operator=(const save_t&) -> save_t& = default;
};

enum save_format : int {
    /** Legacy save layout; uncompressed JSON as loose files */
    V1 = 0,

    /** Current save format - compressed tuples in SQLite3 */
    V2_COMPRESSED_SQLITE3 = 1,
};

/**
 * Structure containing metadata about a world. No actual world data is processed here.
 *
 * The actual instances are owned by the worldfactory class. All other classes should
 * only have a pointer to one of these owned instances.
 */
struct WORLDINFO {
public:
    /**
     * @returns A path to a folder in the file system that should contain
     * all the world specific files. It depends on @ref world_name,
     * changing that will also change the result of this function.
     */
    auto folder_path() const -> std::string;

    std::string world_name;
    options_manager::options_container WORLD_OPTIONS;
    std::vector<save_t> world_saves;
    save_format world_save_format;

    /**
     * A (possibly empty) list of (idents of) mods that
     * should be loaded for this world.
     */
    std::vector<mod_id> active_mod_order;

    WORLDINFO();
    void COPY_WORLD(const WORLDINFO* world_to_copy);

    auto save_exists(const save_t& name) const -> bool;
    void add_save(const save_t& name);

    auto save(bool is_conversion = false) const -> bool;

    void load_options(JsonIn& jsin);
    auto load_options() -> bool;
    void load_legacy_options(std::istream& fin);
};

class world {
public:
    world(WORLDINFO* info);
    ~world();

    WORLDINFO* info;

    /**
     * Right now, each file write is independent of the others. Once we start
     * migrating to SQLite, each save would happen in a single transaction. This
     * gives two benefits: (1) atomicity, and (2) performance.
     *
     * When using the V1 non-sqlite save system, this merely records some metadata
     * so we can print how long the save took.
     */
    /**@{*/
    void start_save_tx();
    auto commit_save_tx() -> int64_t;
    auto rollback_save_tx() -> void;
    auto is_save_tx_active() const -> bool { return save_tx_start_ts != 0; }
    void release_player_db();
    /**@}*/

    /*
     * Targeted/domain-specific file operations. Different save formats may choose to
     * lay out files differently, so centralize file placement logic here rather than
     * scattering it throughout the codebase.
     */
    // Dimension-aware overloads.
    // dim_id == "" → primary path; dim_id != "" → "dimensions/<dim_id>/..." subdir.
    // Obtain dim_id from the owning buffer, not global state.

    auto read_map_omt(
        const std::string& dim_id, const tripoint_abs_omt& omt_addr, file_read_json_fn reader) const
        -> bool;
    auto write_map_omt(
        const std::string& dim_id, const tripoint_abs_omt& omt_addr, file_write_fn writer) const
        -> bool;

    auto overmap_exists(const std::string& dim_id, const point_abs_om& p) const -> bool;
    auto read_overmap(const std::string& dim_id, const point_abs_om& p, file_read_fn reader) const
        -> bool;
    auto read_overmap_player_visibility(
        const std::string& dim_id, const point_abs_om& p, file_read_fn reader) -> bool;
    auto write_overmap(const std::string& dim_id, const point_abs_om& p, file_write_fn writer) const
        -> bool;
    auto write_overmap_player_visibility(
        const std::string& dim_id, const point_abs_om& p, file_write_fn writer) -> bool;

    auto read_player_mm_omt(
        const std::string& dim_id, const tripoint_abs_mmr& p, file_read_json_fn reader) -> bool;
    auto write_player_mm_omt(
        const std::string& dim_id, const tripoint_abs_mmr& p, file_write_fn writer) -> bool;

    // Legacy overloads without dim_id — do not call from background threads.

    /** @deprecated Use read_map_omt(dim_id, ...) */ // NOLINT(cata-text-style)
    auto read_map_omt(const tripoint_abs_omt& omt_addr, file_read_json_fn reader) const -> bool;
    /** @deprecated Use write_map_omt(dim_id, ...) */ // NOLINT(cata-text-style)
    auto write_map_omt(const tripoint_abs_omt& om_addr, file_write_fn writer) const -> bool;

    /** @deprecated Use overmap_exists(dim_id, ...) */ // NOLINT(cata-text-style)
    auto overmap_exists(const point_abs_om& p) const -> bool;
    /** @deprecated Use read_overmap(dim_id, ...) */ // NOLINT(cata-text-style)
    auto read_overmap(const point_abs_om& p, file_read_fn reader) const -> bool;
    /** @deprecated Use read_overmap_player_visibility(dim_id, ...) */ // NOLINT(cata-text-style)
    auto read_overmap_player_visibility(const point_abs_om& p, file_read_fn reader) -> bool;
    /** @deprecated Use write_overmap(dim_id, ...) */ // NOLINT(cata-text-style)
    auto write_overmap(const point_abs_om& p, file_write_fn writer) const -> bool;
    /** @deprecated Use write_overmap_player_visibility(dim_id, ...) */ // NOLINT(cata-text-style)
    auto write_overmap_player_visibility(const point_abs_om& p, file_write_fn writer) -> bool;

    /** @deprecated Use read_player_mm_omt(dim_id, ...) */ // NOLINT(cata-text-style)
    auto read_player_mm_omt(const tripoint_abs_mmr& p, file_read_json_fn reader) -> bool;
    /** @deprecated Use write_player_mm_omt(dim_id, ...) */ // NOLINT(cata-text-style)
    auto write_player_mm_omt(const tripoint_abs_mmr& p, file_write_fn writer) -> bool;

    /*
     * Player-specific file operations. Paths will be prefixed with the player's save ID.
     */
    auto player_file_exist(const std::string& path) -> bool;
    auto write_to_player_file(
        const std::string& path, file_write_fn writer, const char* fail_message = nullptr) -> bool;
    auto read_from_player_file(const std::string& path, file_read_fn reader, bool optional = true)
        -> bool;
    auto read_from_player_file_json(
        const std::string& path, file_read_json_fn reader, bool optional = true) -> bool;

    /*
     * Generic file operations, acting as a catch-all for miscellaneous save files
     * living in the root of the world directory.
     */
    auto assure_dir_exist(const std::string& path) const -> bool;
    auto file_exist(const std::string& path) const -> bool;

    /**
     * If fail_message is provided, this method will eat any exceptions and display a popup with the
     * exception detail and the message. If fail_message is not provided, the exception will be
     * propagated.
     *
     * To eat any exceptions and not display a popup, pass the empty string as fail_message.
     *
     * @param path The path to write to.
     * @param writer The function that writes to the file.
     * @param fail_message The message to display if the write fails.
     * @return True if the write was successful, false otherwise.
     */
    auto write_to_file(
        const std::string& path, file_write_fn writer, const char* fail_message = nullptr) const
        -> bool;
    auto read_from_file(const std::string& path, file_read_fn reader, bool optional = true) const
        -> bool;
    auto read_from_file_json(
        const std::string& path, file_read_json_fn reader, bool optional = true) const -> bool;
    auto has_dimension_data(const std::string& dim_id) -> bool;
    auto delete_dimension_data(const std::string& dim_id) -> bool;

    /**
     * Convert (copy) the save data from the old format to the new format.
     * This should only be called from `worldfactory`.
     */
    void convert_from_v1(const std::unique_ptr<WORLDINFO>& old_world);

private:
    /** If non-zero, indicates we're in the middle of a save event */
    int64_t save_tx_start_ts = 0;

    auto overmap_terrain_filename(const point_abs_om& p) const -> std::string;
    auto overmap_player_filename(const point_abs_om& p) const -> std::string;
    auto get_player_path() const -> std::string;
    auto get_player_paths() const -> std::vector<std::string>;

    std::unique_ptr<sqlite_map_db> map_db;

    sqlite3* save_db = nullptr;
    std::string last_save_id = "";
    auto get_player_db() -> sqlite3*;
};
