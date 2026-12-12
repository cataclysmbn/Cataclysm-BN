#include "world.h"

#include "avatar.h"
#include "cata_utility.h"
#include "catacharset.h"
#include "utils/compress.h"
#include "debug.h"
#include "filesystem.h"
#include "game.h"
#include "map/mapbuffer.h"
#include "map/mapbuffer_registry.h"
#include "mod_manager.h"
#include "output.h"
#include "overmap/overmapbuffer_registry.h"
#include "utils/path_info.h"
#include "sqlite3.h"
#include "sqlite_file_prefix.h"
#include "worldfactory.h"
#include "utils/memory_stream.h"
#include "zlib.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <vector>

#define dbg(x) DebugLogFL((x),DC::Main)

namespace
{

auto set_db_busy_timeout( sqlite3 *db ) -> void
{
    if( sqlite3_busy_timeout( db, 5000 ) != SQLITE_OK ) {
        dbg( DL::Error ) << "Failed to set sqlite busy timeout: " << sqlite3_errmsg( db );
        throw std::runtime_error( "Failed to configure sqlite db" );
    }
}

auto exec_sql( sqlite3 *db, const char *sql ) -> void
{
    char *sql_err_msg = nullptr;
    const auto ret = sqlite3_exec( db, sql, nullptr, nullptr, &sql_err_msg );
    if( ret != SQLITE_OK ) {
        const auto err = sql_err_msg ? sql_err_msg : sqlite3_errmsg( db );
        dbg( DL::Error ) << "Failed to execute sqlite statement: " << err;
        sqlite3_free( sql_err_msg );
        throw std::runtime_error( "DB query failed" );
    }
    sqlite3_free( sql_err_msg );
}

/// Run `sql` and return the first column of its first row, or nothing if it fails.
auto query_int( sqlite3 *db, const char *sql ) -> std::optional<int>
{
    auto *stmt = static_cast<sqlite3_stmt *>( nullptr );
    sqlite3_prepare_v2( db, sql, -1, &stmt, nullptr );
    const auto row = sqlite3_step( stmt ) == SQLITE_ROW;
    const auto value = row ? std::optional( sqlite3_column_int( stmt, 0 ) ) : std::nullopt;
    sqlite3_finalize( stmt );
    return value;
}

/// Give the freed pages of `db` back to the file system and truncate its WAL file.
/// With `upgrade`, run one full VACUUM to switch a database made without auto_vacuum to
/// incremental mode. Do it only when the world loads, because VACUUM rewrites the whole file.
/// Skip a database inside a transaction, where VACUUM and checkpoints fail.
auto compact_db( sqlite3 *db, bool upgrade ) -> void
{
    if( !sqlite3_get_autocommit( db ) ) {
        return;
    }
    const auto incremental = query_int( db, "PRAGMA auto_vacuum" ) == 2;
    if( ( incremental || upgrade ) &&
        sqlite3_exec( db, incremental ? "PRAGMA incremental_vacuum" :
                      "PRAGMA auto_vacuum = INCREMENTAL; VACUUM", nullptr, nullptr, nullptr ) != SQLITE_OK ) {
        dbg( DL::Warn ) << "Failed to vacuum sqlite database: " << sqlite3_errmsg( db );
    }
    // After a failed VACUUM the WAL file can be as large as the database. Truncate it then too.
    if( query_int( db, "PRAGMA wal_checkpoint(TRUNCATE)" ) != 0 ) {
        dbg( DL::Warn ) << "Failed to truncate sqlite WAL file: " << sqlite3_errmsg( db );
    }
}

auto open_db( const std::string &path ) -> sqlite3 *
{
    sqlite3 *db = nullptr;

    auto ret = sqlite3_initialize();
    if( ret != SQLITE_OK ) {
        dbg( DL::Error ) << "Failed to initialize sqlite3 (Error " << ret << ")";
        throw std::runtime_error( "Failed to initialize sqlite3" );
    }

    ret = sqlite3_open_v2( path.c_str(), &db,
                           SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, NULL );
    if( ret != SQLITE_OK ) {
        dbg( DL::Error ) << "Failed to open db" << path << " (Error " << ret << ")";
        sqlite3_close( db );
        throw std::runtime_error( "Failed to open db" );
    }

    set_db_busy_timeout( db );

    auto sql = R"sql(
        PRAGMA auto_vacuum = INCREMENTAL;
        CREATE TABLE IF NOT EXISTS files (
            path           TEXT PRIMARY KEY NOT NULL,
            parent         TEXT NOT NULL,
            compression    TEXT DEFAULT NULL,
            data           BLOB NOT NULL
        );
    )sql";

    exec_sql( db, sql );

    return db;
}

auto open_read_db( const std::string &path ) -> sqlite3 *
{
    sqlite3 *db = nullptr;
    const auto ret = sqlite3_open_v2( path.c_str(), &db,
                                      SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX, nullptr );
    if( ret != SQLITE_OK ) {
        dbg( DL::Error ) << "Failed to open read db" << path << " (Error " << ret << ")";
        sqlite3_close( db );
        throw std::runtime_error( "Failed to open db" );
    }

    set_db_busy_timeout( db );
    // WAL readers may need write access to sidecar bookkeeping files.
    exec_sql( db, "PRAGMA query_only=ON" );
    return db;
}

} // namespace

save_t::save_t( const std::string &name ): name( name ) {}

std::string save_t::decoded_name() const
{
    return name;
}

std::string save_t::base_path() const
{
    return base64_encode( name );
}

save_t save_t::from_save_id( const std::string &save_id )
{
    return save_t( save_id );
}

save_t save_t::from_base_path( const std::string &base_path )
{
    return save_t( base64_decode( base_path ) );
}

std::string WORLDINFO::folder_path() const
{
    return PATH_INFO::savedir() + world_name;
}

WORLDINFO::WORLDINFO()
{
    world_name = world_generator->get_next_valid_worldname();
    WORLD_OPTIONS = get_options().get_world_defaults();
    world_save_format = save_format::V2_COMPRESSED_SQLITE3;

    world_saves.clear();
    active_mod_order = world_generator->get_mod_manager().get_default_mods();
}

void WORLDINFO::COPY_WORLD( const WORLDINFO *world_to_copy )
{
    world_name = world_to_copy->world_name + "_copy";
    WORLD_OPTIONS = world_to_copy->WORLD_OPTIONS;
    world_save_format = world_to_copy->world_save_format;
    active_mod_order = world_to_copy->active_mod_order;
}

bool WORLDINFO::save_exists( const save_t &name ) const
{
    return std::ranges::contains( world_saves, name );
}

void WORLDINFO::add_save( const save_t &name )
{
    if( !save_exists( name ) ) {
        world_saves.push_back( name );
    }
}

void WORLDINFO::load_options( JsonIn &jsin )
{
    auto &opts = get_options();

    jsin.start_array();
    while( !jsin.end_array() ) {
        JsonObject jo = jsin.get_object();
        jo.allow_omitted_members();
        const std::string name = opts.migrateOptionName( jo.get_string( "name" ) );
        const std::string value = opts.migrateOptionValue( jo.get_string( "name" ),
                                  jo.get_string( "value" ) );

        if( opts.has_option( name ) && opts.get_option( name ).getPage() == "world_default" ) {
            WORLD_OPTIONS[ name ].setValue( value );
        }
    }
}

void WORLDINFO::load_legacy_options( std::istream &fin )
{
    auto &opts = get_options();

    //load legacy txt
    std::string sLine;
    while( !fin.eof() ) {
        getline( fin, sLine );
        if( !sLine.empty() && sLine[0] != '#' && std::count( sLine.begin(), sLine.end(), ' ' ) == 1 ) {
            size_t ipos = sLine.find( ' ' );
            // make sure that the option being loaded is part of the world_default page in OPTIONS
            // In 0.C some lines consisted of a space and nothing else
            const std::string name = opts.migrateOptionName( sLine.substr( 0, ipos ) );
            const std::string value = opts.migrateOptionValue( sLine.substr( 0, ipos ), sLine.substr( ipos + 1,
                                      sLine.length() ) );

            if( ipos != 0 && opts.get_option( name ).getPage() == "world_default" ) {
                WORLD_OPTIONS[name].setValue( value );
            }
        }
    }
}

bool WORLDINFO::load_options()
{
    WORLD_OPTIONS = get_options().get_world_defaults();

    using namespace std::placeholders;
    const auto path = folder_path() + "/" + PATH_INFO::worldoptions();
    return read_from_file_json( path, [&]( JsonIn & jsin ) {
        load_options( jsin );
    }, true );
}

bool WORLDINFO::save( const bool is_conversion ) const
{
    if( !assure_dir_exist( folder_path() ) ) {
        DebugLog( DL::Error, DC::Main ) << "Unable to create or open world[" << world_name
                                        << "] directory for saving";
        return false;
    }

    if( !is_conversion ) {
        const auto savefile = folder_path() + "/" + PATH_INFO::worldoptions();
        const bool saved = write_to_file( savefile, [&]( std::ostream & fout ) {
            JsonOut jout( fout );

            jout.start_array();

            for( auto &elem : WORLD_OPTIONS ) {
                // Skip hidden option because it is set by mod and should not be saved
                if( !elem.second.getDefaultText().empty() ) {
                    jout.start_object();

                    jout.member( "info", elem.second.getTooltip() );
                    jout.member( "default", elem.second.getDefaultText( false ) );
                    jout.member( "name", elem.first );
                    jout.member( "value", elem.second.getValue( true ) );

                    jout.end_object();
                }
            }

            jout.end_array();
        }, _( "world data" ) );
        if( !saved ) {
            return false;
        }
    }

    world_generator->get_mod_manager().save_mods_list( const_cast<WORLDINFO *>( this ) );

    // If the world is a V2 world and there's no SQLite3 file yet, create a blank one.
    // We infer that the world is V2 if there's a map.sqlite3 file in the world directory.
    // When a world is freshly created, we need to create a file here to remember the users'
    // choice of world save format.
    if( world_save_format == save_format::V2_COMPRESSED_SQLITE3 &&
        !file_exist( folder_path() + "/map.sqlite3" ) ) {
        auto *db = open_db( folder_path() + "/map.sqlite3" );
        sqlite3_close( db );
    }
    return true;
}

void load_world_option( const JsonObject &jo )
{
    auto arr = jo.get_array( "options" );
    if( arr.empty() ) {
        jo.throw_error( "no options specified", "options" );
    }
    for( const std::string line : arr ) {
        get_options().get_option( line ).setValue( "true" );
    }
}

//load external option from json
void load_external_option( const JsonObject &jo )
{
    auto name = jo.get_string( "name" );
    auto stype = jo.get_string( "stype" );
    options_manager &opts = get_options();
    if( !opts.has_option( name ) ) {
        auto sinfo = jo.get_string( "info" );
        opts.add_external( name, "external_options", stype, sinfo, sinfo );
    }
    auto &opt = opts.external_overrides.try_emplace( name, opts.get_option( name ) ).first->second;
    if( stype == "float" ) {
        opt.setValue( static_cast<float>( jo.get_float( "value" ) ) );
    } else if( stype == "int" ) {
        opt.setValue( jo.get_int( "value" ) );
    } else if( stype == "bool" ) {
        if( jo.get_bool( "value" ) ) {
            opt.setValue( "true" );
        } else {
            opt.setValue( "false" );
        }
    } else if( stype == "string" ) {
        opt.setValue( jo.get_string( "value" ) );
    } else {
        jo.throw_error( "Unknown or unsupported stype for external option", "stype" );
    }
    // Just visit this member if it exists
    if( jo.has_member( "info" ) ) {
        jo.get_string( "info" );
    }
}

namespace
{

auto file_exist_in_db( sqlite3 *db, const std::string &path ) -> bool
{
    int fileCount = 0;
    const char *sql = "SELECT count() FROM files WHERE path = :path";
    sqlite3_stmt *stmt = nullptr;

    if( sqlite3_prepare_v2( db, sql, -1, &stmt, nullptr ) != SQLITE_OK ) {
        dbg( DL::Error ) << "Failed to prepare statement: " << sqlite3_errmsg( db ) << '\n';
        throw std::runtime_error( "DB query failed" );
    }

    if( sqlite3_bind_text( stmt, sqlite3_bind_parameter_index( stmt, ":path" ), path.c_str(), -1,
                           SQLITE_TRANSIENT ) != SQLITE_OK ) {
        dbg( DL::Error ) << "Failed to bind parameter: " << sqlite3_errmsg( db ) << '\n';
        sqlite3_finalize( stmt );
        throw std::runtime_error( "DB query failed" );
    }

    if( sqlite3_step( stmt ) == SQLITE_ROW ) {
        // Retrieve the count result
        fileCount = sqlite3_column_int( stmt, 0 );
    } else {
        dbg( DL::Error ) << "Failed to execute query: " << sqlite3_errmsg( db ) << '\n';
        sqlite3_finalize( stmt );
        throw std::runtime_error( "DB query failed" );
    }

    sqlite3_finalize( stmt );

    return fileCount > 0;
}

struct db_write_payload {
    std::string path;
    std::string parent;
    std::vector<std::byte> data;
};

auto make_db_write_payload( const std::string &path,
                            file_write_fn writer ) -> db_write_payload
{
    std::ostringstream oss;
    writer( oss );
    auto data = oss.str();

    std::vector<std::byte> compressed_data;
    zlib_compress( data, compressed_data );

    const auto base_pos = path.find_last_of( "/\\" );
    auto parent = ( base_pos == std::string::npos ) ? "" : path.substr( 0, base_pos );

    return { .path = path, .parent = parent, .data = compressed_data };
}

auto write_payload_to_db( sqlite3 *db, const db_write_payload &payload ) -> void
{
    auto sql = R"sql(
        INSERT INTO files(path, parent, data, compression)
        VALUES (:path, :parent, :data, 'zlib')
        ON CONFLICT(path) DO UPDATE
            SET data = excluded.data,
                parent = excluded.parent,
                compression = excluded.compression;
    )sql";

    sqlite3_stmt *stmt = nullptr;

    if( sqlite3_prepare_v2( db, sql, -1, &stmt, nullptr ) != SQLITE_OK ) {
        dbg( DL::Error ) << "Failed to prepare statement: " << sqlite3_errmsg( db ) << '\n';
        throw std::runtime_error( "DB query failed" );
    }

    if( sqlite3_bind_text( stmt, sqlite3_bind_parameter_index( stmt, ":path" ), payload.path.c_str(),
                           -1,
                           SQLITE_TRANSIENT ) != SQLITE_OK ||
        sqlite3_bind_text( stmt, sqlite3_bind_parameter_index( stmt, ":parent" ), payload.parent.c_str(),
                           -1,
                           SQLITE_TRANSIENT ) != SQLITE_OK ||
        sqlite3_bind_blob( stmt, sqlite3_bind_parameter_index( stmt, ":data" ), payload.data.data(),
                           payload.data.size(), SQLITE_TRANSIENT ) != SQLITE_OK ) {
        dbg( DL::Error ) << "Failed to bind parameters: " << sqlite3_errmsg( db ) << '\n';
        sqlite3_finalize( stmt );
        throw std::runtime_error( "DB query failed" );
    }

    if( sqlite3_step( stmt ) != SQLITE_DONE ) {
        dbg( DL::Error ) << "Failed to execute query: " << sqlite3_errmsg( db ) << '\n';
        sqlite3_finalize( stmt );
        throw std::runtime_error( "DB query failed" );
    }
    sqlite3_finalize( stmt );
}

auto write_to_db( sqlite3 *db, const std::string &path, file_write_fn writer ) -> void
{
    write_payload_to_db( db, make_db_write_payload( path, writer ) );
}

auto lexicographic_prefix_end( std::string prefix ) -> std::string
{
    for( auto index = prefix.size(); index > 0; --index ) {
        const auto byte = static_cast<unsigned char>( prefix[index - 1] );
        if( byte != std::numeric_limits<unsigned char>::max() ) {
            prefix[index - 1] = static_cast<char>( byte + 1 );
            prefix.resize( index );
            return prefix;
        }
    }

    return {};
}

auto file_prefix_exists_in_db( sqlite3 *db, const std::string &path_prefix ) -> bool
{
    const auto result = query_sqlite_file_prefix( db, path_prefix, sqlite_prefix_operation::exists );
    if( !result ) {
        dbg( DL::Error ) << result.error();
        throw std::runtime_error( "DB query failed" );
    }
    return *result == SQLITE_ROW;
}

auto delete_from_db_by_prefix( sqlite3 *db, const std::string &path_prefix ) -> void
{
    const auto result = query_sqlite_file_prefix( db, path_prefix, sqlite_prefix_operation::erase );
    if( !result ) {
        dbg( DL::Error ) << result.error();
        throw std::runtime_error( "DB query failed" );
    }
    compact_db( db, false );
}

auto read_from_db( sqlite3 *db, const std::string &path, file_read_fn reader,
                   bool optional ) -> bool
{
    const char *sql = "SELECT data, compression FROM files WHERE path = :path LIMIT 1";

    sqlite3_stmt *stmt = nullptr;

    if( sqlite3_prepare_v2( db, sql, -1, &stmt, nullptr ) != SQLITE_OK ) {
        dbg( DL::Error ) << "Failed to prepare statement: " << sqlite3_errmsg( db ) << '\n';
        throw std::runtime_error( "DB query failed" );
    }
    // Also runs when the reader throws; an open statement hides newer writes from later reads.
    const auto finalize = on_out_of_scope( [&]() {
        sqlite3_finalize( stmt );
    } );

    if( sqlite3_bind_text( stmt, sqlite3_bind_parameter_index( stmt, ":path" ), path.c_str(), -1,
                           SQLITE_TRANSIENT ) != SQLITE_OK ) {
        dbg( DL::Error ) << "Failed to bind parameter: " << sqlite3_errmsg( db ) << '\n';
        throw std::runtime_error( "DB query failed" );
    }

    if( sqlite3_step( stmt ) == SQLITE_ROW ) {
        // Retrieve the count result
        const void *blobData = sqlite3_column_blob( stmt, 0 );
        int blobSize = sqlite3_column_bytes( stmt, 0 );
        auto compression_raw = sqlite3_column_text( stmt, 1 );
        std::string compression = compression_raw ? reinterpret_cast<const char *>( compression_raw ) : "";

        if( blobData == nullptr ) {
            return false; // Return an empty string if there's no data
        }

        std::string dataString;
        if( compression.empty() ) {
            dataString = std::string( static_cast<const char *>( blobData ), blobSize );
        } else if( compression == "zlib" ) {
            zlib_decompress( blobData, blobSize, dataString );
        } else {
            throw std::runtime_error( "Unknown compression format: " + compression );
        }

        // JSON is parsed much faster from a memory stream than from a string stream.
        memory_istream stream( std::move( dataString ) );
        reader( stream );
    } else {
        auto err = sqlite3_errmsg( db );

        if( !optional ) {
            dbg( DL::Error ) << "Failed to execute query: " << err << '\n';
            throw std::runtime_error( "DB query failed" );
        }
        return false;
    }

    return true;
}

auto read_from_db_json( sqlite3 *db, const std::string &path, file_read_json_fn reader,
                        bool optional ) -> bool
{
    return read_from_db( db, path, [&]( std::istream & fin ) {
        JsonIn jsin( fin, path );
        reader( jsin );
    }, optional );
}

} // namespace

auto query_sqlite_file_prefix( sqlite3 *db, const std::string &prefix,
                               const sqlite_prefix_operation operation ) -> std::expected<int, std::string>
{
    const auto prefix_end = lexicographic_prefix_end( prefix );
    const auto read_only = operation == sqlite_prefix_operation::exists;
    const auto sql = std::string( read_only ? "SELECT 1 FROM files" : "DELETE FROM files" ) +
                     " WHERE path >= ?1" + ( prefix_end.empty() ? "" : " AND path < ?2" ) +
                     ( read_only ? " LIMIT 1" : "" );
    auto *raw_statement = static_cast<sqlite3_stmt *>( nullptr );
    const auto prepared = sqlite3_prepare_v2( db, sql.c_str(), -1, &raw_statement, nullptr );
    const auto statement = std::unique_ptr<sqlite3_stmt, decltype( &sqlite3_finalize )>(
                               raw_statement, &sqlite3_finalize );
    if( prepared != SQLITE_OK ) {
        return std::unexpected( "Failed to prepare statement: " + std::string( sqlite3_errmsg( db ) ) );
    }
    if( sqlite3_bind_text( statement.get(), 1, prefix.c_str(), -1, SQLITE_TRANSIENT ) != SQLITE_OK ||
        ( !prefix_end.empty() &&
          sqlite3_bind_text( statement.get(), 2, prefix_end.c_str(), -1, SQLITE_TRANSIENT ) != SQLITE_OK ) ) {
        return std::unexpected( "Failed to bind parameter: " + std::string( sqlite3_errmsg( db ) ) );
    }
    const auto result = sqlite3_step( statement.get() );
    if( result != SQLITE_DONE && !( read_only && result == SQLITE_ROW ) ) {
        return std::unexpected( "Failed to execute query: " + std::string( sqlite3_errmsg( db ) ) );
    }
    return result;
}

class sqlite_map_db
{
    public:
        explicit sqlite_map_db( const std::string &path );
        ~sqlite_map_db();

        sqlite_map_db( const sqlite_map_db & ) = delete;
        auto operator=( const sqlite_map_db & ) -> sqlite_map_db & = delete;
        sqlite_map_db( sqlite_map_db && ) = delete;
        auto operator=( sqlite_map_db && ) -> sqlite_map_db & = delete;

        auto begin_transaction() -> void;
        auto commit_transaction() -> void;
        auto rollback_transaction() -> void;
        auto write( const std::string &path, file_write_fn writer ) -> void;
        auto delete_prefix( const std::string &path_prefix ) -> void;
        auto exists( const std::string &path ) const -> bool;
        auto exists_prefix( const std::string &path_prefix ) const -> bool;
        auto read( const std::string &path, file_read_fn reader, bool optional ) const -> bool;
        auto read_json( const std::string &path, file_read_json_fn reader, bool optional ) const -> bool;

    private:
        auto read_connection() const -> sqlite3 *;

        std::string path_;
        sqlite3 *writer_db_ = nullptr;
        mutable std::mutex write_mutex_;
        /// True after a write fails in the open transaction. Skip other writes until it ends.
        bool transaction_failed_ = false;
        mutable std::mutex readers_mutex_;
        mutable std::unordered_map<std::thread::id, sqlite3 *> reader_dbs_;
};

sqlite_map_db::sqlite_map_db( const std::string &path )
    : path_( path )
    , writer_db_( open_db( path ) )
{
    exec_sql( writer_db_, "PRAGMA journal_mode=WAL" );
    compact_db( writer_db_, true );
}

sqlite_map_db::~sqlite_map_db()
{
    {
        const auto lock = std::lock_guard<std::mutex>( readers_mutex_ );
        std::ranges::for_each( reader_dbs_, []( const auto & reader_entry ) {
            sqlite3_close( reader_entry.second );
        } );
        reader_dbs_.clear();
    }

    if( writer_db_ ) {
        sqlite3_close( writer_db_ );
    }
}

auto sqlite_map_db::begin_transaction() -> void
{
    const auto lock = std::lock_guard<std::mutex>( write_mutex_ );
    transaction_failed_ = false;
    exec_sql( writer_db_, "BEGIN TRANSACTION" );
}

auto sqlite_map_db::commit_transaction() -> void
{
    const auto lock = std::lock_guard<std::mutex>( write_mutex_ );
    transaction_failed_ = false;
    exec_sql( writer_db_, "COMMIT" );
}

auto sqlite_map_db::rollback_transaction() -> void
{
    const auto lock = std::lock_guard<std::mutex>( write_mutex_ );
    transaction_failed_ = false;
    if( !sqlite3_get_autocommit( writer_db_ ) ) {
        exec_sql( writer_db_, "ROLLBACK" );
    }
}

auto sqlite_map_db::write( const std::string &path, file_write_fn writer ) -> void
{
    // Overmaps are saved in parallel, so other writes can wait behind a failed one. On some
    // errors, such as SQLITE_FULL and SQLITE_IOERR, SQLite rolls back the whole transaction
    // itself. Writes after that would each commit on their own. So after a write fails in a
    // transaction, skip all other writes until the transaction ends. The error is then logged once.
    // Check before the serialization too, so a skipped write does not serialize its data.
    const auto throw_if_failed = [this]() {
        if( transaction_failed_ ) {
            throw std::runtime_error( "DB query failed" );
        }
    };
    auto lock = std::unique_lock<std::mutex>( write_mutex_ );
    throw_if_failed();
    lock.unlock();
    const auto payload = make_db_write_payload( path, writer );
    lock.lock();
    throw_if_failed();
    const auto in_transaction = !sqlite3_get_autocommit( writer_db_ );
    try {
        write_payload_to_db( writer_db_, payload );
    } catch( ... ) {
        transaction_failed_ = in_transaction;
        throw;
    }
}

auto sqlite_map_db::delete_prefix( const std::string &path_prefix ) -> void
{
    const auto lock = std::lock_guard<std::mutex>( write_mutex_ );
    delete_from_db_by_prefix( writer_db_, path_prefix );
}

auto sqlite_map_db::exists( const std::string &path ) const -> bool
{
    return file_exist_in_db( read_connection(), path );
}

auto sqlite_map_db::exists_prefix( const std::string &path_prefix ) const -> bool
{
    return file_prefix_exists_in_db( read_connection(), path_prefix );
}

auto sqlite_map_db::read( const std::string &path, file_read_fn reader,
                          bool optional ) const -> bool
{
    return read_from_db( read_connection(), path, reader, optional );
}

auto sqlite_map_db::read_json( const std::string &path, file_read_json_fn reader,
                               bool optional ) const -> bool
{
    return read_from_db_json( read_connection(), path, reader, optional );
}

auto sqlite_map_db::read_connection() const -> sqlite3 *
{
    const auto lock = std::lock_guard<std::mutex>( readers_mutex_ );
    const auto thread_id = std::this_thread::get_id();
    if( const auto reader_iter = reader_dbs_.find( thread_id ); reader_iter != reader_dbs_.end() ) {
        return reader_iter->second;
    }

    auto *reader_db = open_read_db( path_ );
    reader_dbs_.emplace( thread_id, reader_db );
    return reader_db;
}

world::world( WORLDINFO *info )
    : info( info )
    , save_tx_start_ts( 0 )
{
    if( !assure_dir_exist( "" ) ) {
        dbg( DL::Error ) << "Unable to create or open world directory structure: " << info->folder_path();
    }

    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        map_db = std::make_unique<sqlite_map_db>( info->folder_path() + "/map.sqlite3" );
    } else {
        if( !assure_dir_exist( "/maps" ) ) {
            dbg( DL::Error ) << "Unable to create or open world directory structure: " << info->folder_path();
        }
    }
}

world::~world()
{
    if( save_tx_start_ts != 0 ) {
        dbg( DL::Error ) << "Save transaction was not committed before world destruction";
    }

    if( save_db ) {
        sqlite3_close( save_db );
    }
}

void world::release_player_db()
{
    if( save_db ) {
        sqlite3_close( save_db );
        save_db = nullptr;
        last_save_id.clear();
    }
}

void world::start_save_tx()
{
    if( save_tx_start_ts != 0 ) {
        throw std::runtime_error( "Attempted to start a save transaction while one was already in progress" );
    }
    save_tx_start_ts = std::chrono::duration_cast< std::chrono::milliseconds >(
                           std::chrono::system_clock::now().time_since_epoch()
                       ).count();

    try {
        if( map_db ) {
            map_db->begin_transaction();
        }
        if( save_db ) {
            exec_sql( save_db, "BEGIN TRANSACTION" );
        }
    } catch( ... ) {
        rollback_save_tx();
        throw;
    }
}

int64_t world::commit_save_tx()
{
    if( save_tx_start_ts == 0 ) {
        throw std::runtime_error( "Attempted to commit a save transaction while none was in progress" );
    }

    try {
        if( map_db ) {
            map_db->commit_transaction();
        }
        if( save_db ) {
            exec_sql( save_db, "COMMIT" );
        }
    } catch( ... ) {
        // A database already committed is durable; roll back the remaining transaction and
        // retain pending map payloads so a subsequent save can finish the other database.
        rollback_save_tx();
        throw;
    }
    MAPBUFFER_REGISTRY.for_each( []( const dimension_id & /*dim*/, mapbuffer & buffer ) {
        buffer.finish_save_tx( true );
    } );

    int64_t now = std::chrono::duration_cast< std::chrono::milliseconds >(
                      std::chrono::system_clock::now().time_since_epoch()
                  ).count();
    int64_t duration = now - save_tx_start_ts;
    save_tx_start_ts = 0;
    return duration;
}

auto world::rollback_save_tx() -> void
{
    if( !is_save_tx_active() ) {
        return;
    }
    if( map_db ) {
        map_db->rollback_transaction();
    }
    if( save_db && !sqlite3_get_autocommit( save_db ) ) {
        exec_sql( save_db, "ROLLBACK" );
    }
    MAPBUFFER_REGISTRY.for_each( []( const dimension_id & /*dim*/, mapbuffer & buffer ) {
        buffer.finish_save_tx( false );
    } );
    save_tx_start_ts = 0;
}

/**
 * DOMAIN SPECIFIC: MAP
 */

// Path helpers — dimension-aware.
// Primary dimension (dim_id == ""): maps/<seg>/..., o.<x>.<y>, .seen.<x>.<y>, <x>.<y>.<z>.mmr
// Non-primary (dim_id != ""):      dimensions/<dim_id>/maps/<seg>/..., etc.
// dim_prefix_path() prepends "dimensions/<dim_id>/" when dim_id is non-empty.

static std::string dim_prefix_path( const std::string &dim_id )
{
    if( dim_id.empty() ) {
        return {};
    }
    return "dimensions/" + dim_id + "/";
}

auto is_safe_dimension_data_id( const std::string &dim_id ) -> bool
{
    return !dim_id.empty() && dim_id != "." && dim_id != ".." &&
           dim_id.find( '\0' ) == std::string::npos && dim_id.find_first_of( "/\\" ) == std::string::npos;
}

static std::string get_omt_dirname( const std::string &dim_id, const tripoint_abs_omt &omt_addr )
{
    const auto segment_addr = project_to<coords::seg>( omt_addr );
    return string_format( "%smaps/%d.%d.%d",
                          dim_prefix_path( dim_id ),
                          segment_addr.x(), segment_addr.y(), segment_addr.z() );
}

static std::string get_omt_filename( const tripoint_abs_omt &omt_addr )
{
    return string_format( "%d.%d.%d.map", omt_addr.x(), omt_addr.y(), omt_addr.z() );
}

static std::string get_overmap_terrain_filename( const std::string &dim_id,
        const point_abs_om &p )
{
    return string_format( "%so.%d.%d", dim_prefix_path( dim_id ), p.x(), p.y() );
}

static std::string get_overmap_player_filename( const std::string &dim_id,
        const point_abs_om &p )
{
    return string_format( "%s.seen.%d.%d", dim_prefix_path( dim_id ), p.x(), p.y() );
}

static std::string get_mm_filename( const std::string &dim_id, const tripoint_abs_mmr &p )
{
    return string_format( "%s%d.%d.%d.mmr", dim_prefix_path( dim_id ), p.x(), p.y(), p.z() );
}

bool world::read_map_omt( const std::string &dim_id, const tripoint_abs_omt &omt_addr,
                          file_read_json_fn reader ) const
{
    const std::string dirname = get_omt_dirname( dim_id, omt_addr );
    std::string omt_path = dirname + "/" + get_omt_filename( omt_addr );

    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        return map_db->read_json( omt_path, reader, true );
    } else {
        if( !file_exist( omt_path ) ) {
            // Fix for old saves where the path was generated using std::stringstream,
            // which may insert locale-specific thousands separators.
            std::ostringstream buf;
            buf << dirname << "/" << omt_addr.x() << "." << omt_addr.y() << "." << omt_addr.z() << ".map";
            if( file_exist( buf.str() ) ) {
                omt_path = buf.str();
            }
        }
        return read_from_file_json( omt_path, reader, true );
    }
}

bool world::write_map_omt( const std::string &dim_id, const tripoint_abs_omt &omt_addr,
                           file_write_fn writer ) const
{
    const std::string dirname = get_omt_dirname( dim_id, omt_addr );
    const std::string omt_path = dirname + "/" + get_omt_filename( omt_addr );

    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        map_db->write( omt_path, writer );
        return true;
    } else {
        assure_dir_exist( dirname );
        return write_to_file( omt_path, writer );
    }
}

bool world::overmap_exists( const std::string &dim_id, const point_abs_om &p ) const
{
    const auto fname = get_overmap_terrain_filename( dim_id, p );
    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        return map_db->exists( fname );
    } else {
        return file_exist( fname );
    }
}

bool world::read_overmap( const std::string &dim_id, const point_abs_om &p,
                          file_read_fn reader ) const
{
    const auto fname = get_overmap_terrain_filename( dim_id, p );
    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        return map_db->read( fname, reader, true );
    } else {
        return read_from_file( fname, reader, true );
    }
}

bool world::read_overmap_player_visibility( const std::string &dim_id, const point_abs_om &p,
        file_read_fn reader )
{
    const auto fname = get_overmap_player_filename( dim_id, p );
    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        sqlite3 *playerdb = get_player_db();
        return read_from_db( playerdb, fname, reader, true );
    } else {
        return read_from_player_file( fname, reader, true );
    }
}

bool world::write_overmap( const std::string &dim_id, const point_abs_om &p,
                           file_write_fn writer ) const
{
    const auto fname = get_overmap_terrain_filename( dim_id, p );
    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        map_db->write( fname, writer );
        return true;
    } else {
        return write_to_file( fname, writer );
    }
}

bool world::write_overmap_player_visibility( const std::string &dim_id, const point_abs_om &p,
        file_write_fn writer )
{
    const auto fname = get_overmap_player_filename( dim_id, p );
    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        write_to_player_db( fname, writer );
        return true;
    } else {
        return write_to_player_file( fname, writer );
    }
}

bool world::read_player_mm_omt( const std::string &dim_id, const tripoint_abs_mmr &p,
                                file_read_json_fn reader )
{
    const auto fname = get_mm_filename( dim_id, p );
    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        sqlite3 *playerdb = get_player_db();
        return read_from_db_json( playerdb, fname, reader, true );
    } else {
        return read_from_player_file_json( ".mm1/" + fname, reader, true );
    }
}

// Legacy overloads — do not call from background threads.

static std::string legacy_dim_id()
{
    // Use the overmapbuffer-registry global rather than g->get_dimension_prefix().
    // Both are kept in sync during normal gameplay, but save_all_overmapbuffers()
    // temporarily overrides g_active_dimension_id so that each dimension's overmaps
    // are written to their own path.  Reading the global here makes that override work.
    return g_active_dimension_id.str();
}

bool world::read_map_omt( const tripoint_abs_omt &omt_addr, file_read_json_fn reader ) const
{
    return read_map_omt( legacy_dim_id(), omt_addr, reader );
}

bool world::write_map_omt( const tripoint_abs_omt &omt_addr, file_write_fn writer ) const
{
    return write_map_omt( legacy_dim_id(), omt_addr, writer );
}

/**
 * DOMAIN SPECIFIC: OVERMAP
 */

std::string world::overmap_terrain_filename( const point_abs_om &p ) const
{
    return get_overmap_terrain_filename( legacy_dim_id(), p );
}

std::string world::overmap_player_filename( const point_abs_om &p ) const
{
    return get_overmap_player_filename( legacy_dim_id(), p );
}

bool world::overmap_exists( const point_abs_om &p ) const
{
    return overmap_exists( legacy_dim_id(), p );
}

bool world::read_overmap( const point_abs_om &p, file_read_fn reader ) const
{
    return read_overmap( legacy_dim_id(), p, reader );
}

bool world::read_overmap_player_visibility( const point_abs_om &p, file_read_fn reader )
{
    return read_overmap_player_visibility( legacy_dim_id(), p, reader );
}

bool world::write_overmap( const point_abs_om &p, file_write_fn writer ) const
{
    return write_overmap( legacy_dim_id(), p, writer );
}

bool world::write_overmap_player_visibility( const point_abs_om &p, file_write_fn writer )
{
    return write_overmap_player_visibility( legacy_dim_id(), p, writer );
}

/**
 * DOMAIN SPECIFIC: MAP MEMORY
 */

bool world::read_player_mm_omt( const tripoint_abs_mmr &p, file_read_json_fn reader )
{
    return read_player_mm_omt( legacy_dim_id(), p, reader );
}

bool world::write_player_mm_omt( const std::string &dim_id, const tripoint_abs_mmr &p,
                                 file_write_fn writer )
{
    const auto fname = get_mm_filename( dim_id, p );
    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        write_to_player_db( fname, writer );
        return true;
    } else {
        const std::string mm_dir = get_player_path() + ".mm1/" + dim_prefix_path( dim_id );
        assure_dir_exist( mm_dir );
        const std::string descr = string_format(
                                      _( "memory map region for (%d,%d,%d)" ),
                                      p.x(), p.y(), p.z() );
        return write_to_player_file( ".mm1/" + fname, writer, descr.c_str() );
    }
}

bool world::write_player_mm_omt( const tripoint_abs_mmr &p, file_write_fn writer )
{
    return write_player_mm_omt( legacy_dim_id(), p, writer );
}

/**
 * PLAYER OPERATIONS
 */

std::string world::get_player_path() const
{
    return base64_encode( g->u.get_save_id() );
}

auto world::get_player_paths() const -> std::vector<std::string>
{
    namespace ranges = std::ranges;
    using namespace std::views;
    auto paths = info->world_saves | transform( &save_t::base_path ) |
                 ranges::to<std::vector>();
    const auto current_path = get_player_path();
    if( !ranges::contains( paths, current_path ) ) {
        paths.push_back( current_path );
    }
    return paths;
}

sqlite3 *world::get_player_db()
{
    // Mutex is required here because parallel save workers call this function concurrently.
    // It serializes the open and migration steps below, which must run as one step on a
    // single connection that matches the current save id:
    //
    // Why this function keeps one connection that matches the current save id:
    // 1. A save id can change while a save transaction is open. Example: the transaction
    //    is open for "Tom" and the save id becomes "Nagi".
    // 2. The "Tom" connection holds that transaction, so it holds the file write lock.
    // 3. A new connection for "Nagi" cannot write. It waits for 5 seconds (busy_timeout)
    //    and then fails with SQLITE_BUSY.
    // 4. If last_save_id still says "Tom", every call repeats this and opens another
    //    connection. Each old connection leaks and keeps its lock.
    //
    // So this function closes the old connection, copies its file to the new save id once,
    // opens one connection, and updates last_save_id.
    static std::mutex player_db_mutex;
    const auto lock = std::lock_guard<std::mutex>( player_db_mutex );

    if( save_db && last_save_id != g->u.get_save_id() ) {
        sqlite3_close( save_db );
        save_db = nullptr;
    }

    if( !save_db ) {
        if( !last_save_id.empty() && last_save_id != g->u.get_save_id() ) {
            copy_file(
                info->folder_path() + "/" + base64_encode( last_save_id ) + ".sqlite3",
                info->folder_path() + "/" + base64_encode( g->u.get_save_id() ) + ".sqlite3"
            );
        }
        save_db = open_db( info->folder_path() + "/" + get_player_path() + ".sqlite3" );
        compact_db( save_db, true );
        last_save_id = g->u.get_save_id();
    }

    // A player connection first opened during a save must join that save's transaction.
    if( is_save_tx_active() && sqlite3_get_autocommit( save_db ) ) {
        exec_sql( save_db, "BEGIN TRANSACTION" );
    }
    return save_db;
}

auto world::write_to_player_db( const std::string &path, file_write_fn writer ) -> void
{
    const auto payload = make_db_write_payload( path, writer );
    // Overmaps are saved in parallel. If SQLite rolls back the save transaction after a failed
    // write, get_player_db() begins a new transaction. Hold the lock from get_player_db() until
    // the write ends. Otherwise a write can run between the rollback and the new transaction and
    // commit on its own.
    static std::mutex player_write_mutex;
    const auto lock = std::lock_guard<std::mutex>( player_write_mutex );
    write_payload_to_db( get_player_db(), payload );
}

bool world::player_file_exist( const std::string &path )
{
    return file_exist( get_player_path() + path );
}

bool world::write_to_player_file( const std::string &path, file_write_fn writer,
                                  const char *fail_message )
{
    return write_to_file( get_player_path() + path, writer, fail_message );
}

bool world::read_from_player_file( const std::string &path, file_read_fn reader,
                                   bool optional )
{
    return read_from_file( get_player_path() + path, reader, optional );
}

bool world::read_from_player_file_json( const std::string &path, file_read_json_fn reader,
                                        bool optional )
{
    return read_from_file_json( get_player_path() + path, reader, optional );
}

/**
 * GENERIC OPERATIONS
 */

bool world::assure_dir_exist( const std::string &path ) const
{
    return ::assure_dir_exist( info->folder_path() + "/" + path );
}

bool world::file_exist( const std::string &path ) const
{
    return ::file_exist( info->folder_path() + "/" + path );
}

bool world::write_to_file( const std::string &path, file_write_fn writer,
                           const char *fail_message ) const
{
    return ::write_to_file( info->folder_path() + "/" + path, writer, fail_message );
}

bool world::read_from_file( const std::string &path, file_read_fn reader,
                            bool optional ) const
{
    return ::read_from_file( info->folder_path() + "/" + path, reader, optional );
}

bool world::read_from_file_json( const std::string &path, file_read_json_fn reader,
                                 bool optional ) const
{
    return ::read_from_file_json( info->folder_path() + "/" + path, reader, optional );
}

auto world::has_dimension_data( const std::string &dim_id ) -> bool
{
    if( !is_safe_dimension_data_id( dim_id ) ) {
        return false;
    }

    const auto dim_prefix = dim_prefix_path( dim_id );
    const auto dimension_data_path = info->folder_path() + "/dimension_data_" + dim_id + ".gsav";
    if( ::file_exist( dimension_data_path ) ) {
        return true;
    }

    const auto player_paths = get_player_paths();
    const auto current_player_path = get_player_path();
    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        const auto has_player_data = std::ranges::any_of( player_paths, [&]( const std::string & path ) {
            const auto db_path = info->folder_path() + "/" + path + ".sqlite3";
            if( !::file_exist( db_path ) ) {
                return false;
            }
            if( path == current_player_path ) {
                return file_prefix_exists_in_db( get_player_db(), dim_prefix );
            }
            auto db = std::unique_ptr<sqlite3, decltype( &sqlite3_close )>(
                          open_read_db( db_path ), &sqlite3_close );
            return file_prefix_exists_in_db( db.get(), dim_prefix );
        } );
        return map_db->exists_prefix( dim_prefix ) || has_player_data;
    }

    return ::dir_exist( info->folder_path() + "/" + dim_prefix ) ||
    std::ranges::any_of( player_paths, [&]( const std::string & path ) {
        return ::dir_exist( info->folder_path() + "/" + path + dim_prefix ) ||
               ::dir_exist( info->folder_path() + "/" + path + ".mm1/" + dim_prefix );
    } );
}

auto world::delete_dimension_data( const std::string &dim_id ) -> bool
{
    if( !is_safe_dimension_data_id( dim_id ) ) {
        return false;
    }

    const auto dim_prefix = dim_prefix_path( dim_id );
    const auto player_paths = get_player_paths();
    const auto current_player_path = get_player_path();
    auto success = true;
    if( info->world_save_format == save_format::V2_COMPRESSED_SQLITE3 ) {
        map_db->delete_prefix( dim_prefix );
        std::ranges::for_each( player_paths, [&]( const std::string & path ) {
            const auto db_path = info->folder_path() + "/" + path + ".sqlite3";
            if( !::file_exist( db_path ) ) {
                return;
            }
            if( path == current_player_path ) {
                delete_from_db_by_prefix( get_player_db(), dim_prefix );
                return;
            }
            auto db = std::unique_ptr<sqlite3, decltype( &sqlite3_close )>(
                          open_db( db_path ), &sqlite3_close );
            delete_from_db_by_prefix( db.get(), dim_prefix );
        } );
    } else {
        success = remove_tree( info->folder_path() + "/" + dim_prefix ) && success;
        std::ranges::for_each( player_paths, [&]( const std::string & path ) {
            success = remove_tree( info->folder_path() + "/" + path + dim_prefix ) && success;
            success = remove_tree( info->folder_path() + "/" + path + ".mm1/" + dim_prefix ) && success;
        } );
    }

    const auto dimension_data_path = info->folder_path() + "/dimension_data_" + dim_id + ".gsav";
    if( ::file_exist( dimension_data_path ) ) {
        success = remove_file( dimension_data_path ) && success;
    }
    return success;
}

static void replaceBackslashes( std::string &input )
{
    std::size_t pos = 0;
    while( ( pos = input.find( '\\', pos ) ) != std::string::npos ) {
        input.replace( pos, 1, "/" );
        pos++; // Move past the replaced character
    }
}

/**
 * Save Conversion
 */
void world::convert_from_v1( const std::unique_ptr<WORLDINFO> &old_world )
{
    dbg( DL::Info ) << "Converting world '" << info->world_name << "' from v1 to v2 format";

    // The map database should already be loaded via the constructor.
    // The save database(s) will need to be created separately here.
    // Transactions are mostly being used for performance reasons rather than consistency.
    map_db->begin_transaction();

    // Keep track of the last used save DB
    sqlite3 *last_save_db = nullptr;
    std::string last_save_id;

    // Begin copying files to the new world folder.
    // This method is BFS, so we'll need to run two passes to keep player-specific
    // files together.
    auto old_world_path = old_world->folder_path() + "/";
    auto root_paths = get_files_from_path( "", old_world->folder_path(), false, true );
    for( auto &file_path : root_paths ) {
        // Remove the old world path prefix from the file path
        std::string part = file_path.substr( old_world_path.size() );
        replaceBackslashes( part );

        // Migrate contents of the maps/ directory into the map database
        if( part == "maps" ) {
            // Recurse down the directory tree and migrate files into sqlite.
            auto subpaths = get_files_from_path( "", file_path, true, true );
            for( auto &subpath : subpaths ) {
                std::string map_path = "maps/" + subpath.substr( file_path.size() + 1 );
                replaceBackslashes( map_path );
                if( !map_path.ends_with( ".map" ) ) {
                    continue;
                }
                ::read_from_file( subpath, [&]( std::istream & fin ) {
                    map_db->write( map_path, [&]( std::ostream & fout ) {
                        fout << fin.rdbuf();
                    } );
                } );
            }
            continue;
        }

        // Migrate o.* files into the map database
        if( part.starts_with( "o." ) ) {
            ::read_from_file( file_path, [&]( std::istream & fin ) {
                map_db->write( part, [&]( std::ostream & fout ) {
                    fout << fin.rdbuf();
                } );
            } );
            continue;
        }

        // Handle player-specific prefixed files
        if( part.find( ".seen." ) != std::string::npos || part.find( ".mm1" ) != std::string::npos ) {
            auto save_id = part.substr( 0, part.find( '.' ) );
            if( save_id != last_save_id ) {
                if( last_save_db ) {
                    sqlite3_exec( last_save_db, "COMMIT", NULL, NULL, NULL );
                    sqlite3_close( last_save_db );
                }
                last_save_db = open_db( info->folder_path() + "/" + save_id + ".sqlite3" );
                last_save_id = save_id;
                sqlite3_exec( last_save_db, "BEGIN TRANSACTION", NULL, NULL, NULL );
            }

            if( part.find( ".seen." ) != std::string::npos ) {
                ::read_from_file( file_path, [&]( std::istream & fin ) {
                    write_to_db( last_save_db, part.substr( save_id.size() ), [&]( std::ostream & fout ) {
                        fout << fin.rdbuf();
                    } );
                } );
            } else {
                // Recurse down the directory tree and migrate files into sqlite.
                auto subpaths = get_files_from_path( "", file_path, true, true );
                for( auto &subpath : subpaths ) {
                    std::string map_path = subpath.substr( file_path.size() + 1 );
                    replaceBackslashes( map_path );
                    if( map_path.ends_with( '/' ) ) {
                        continue;
                    }
                    ::read_from_file( subpath, [&]( std::istream & fin ) {
                        write_to_db( last_save_db, map_path, [&]( std::ostream & fout ) {
                            fout << fin.rdbuf();
                        } );
                    } );
                }
            }

            continue;
        }

        // Copy all other files as-is
        if( !part.ends_with( "/" ) ) {
            copy_file( file_path, info->folder_path() + "/" + part );
        }
    }

    if( last_save_db ) {
        sqlite3_exec( last_save_db, "COMMIT", NULL, NULL, NULL );
        sqlite3_close( last_save_db );
    }

    map_db->commit_transaction();
}
