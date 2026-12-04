#include "android_ui/action_bar_io.h"

#include <ostream>
#include <string>

#include "cata_utility.h"
#include "fstream_utils.h"
#include "json.h"
#include "path_info.h"

namespace action_bar
{

namespace
{

constexpr int file_version = 1;

auto config_path() -> std::string
{
    return PATH_INFO::config_dir() + "action_bar.json";
}

} // namespace

auto load_config() -> config
{
    config cfg = default_config();
    config loaded;
    const bool ok = read_from_file_json( config_path(), [&]( JsonIn & jsin ) {
        JsonObject jo = jsin.get_object();
        for( JsonObject je : jo.get_array( "entries" ) ) {
            loaded.entries.push_back( { .action_id = je.get_string( "id" ),
                                        .state = state_from_string( je.get_string( "state", "more" ) ) } );
        }
    }, true );
    if( ok && !loaded.entries.empty() ) {
        cfg = std::move( loaded );
    }
    normalize( cfg );
    return cfg;
}

auto save_config( const config &cfg ) -> bool
{
    return write_to_file( config_path(), [&]( std::ostream & fout ) {
        JsonOut jout( fout, true );
        jout.start_object();
        jout.member( "version", file_version );
        jout.member( "entries" );
        jout.start_array();
        for( const entry &e : cfg.entries ) {
            jout.start_object();
            jout.member( "id", e.action_id );
            jout.member( "state", state_to_string( e.state ) );
            jout.end_object();
        }
        jout.end_array();
        jout.end_object();
    }, "action bar configuration" );
}

} // namespace action_bar
