#include "catalua_bindings_game_internal.h"
#include "catalua_bindings_utils.h"
#include "catalua/catalua_coord.h"
#include "catalua_luna_doc.h"
#include "game.h"
#include "iexamine.h"
#include "item.h"
#include "item_factory.h"
#include "map/plant_examine.h"
#include "math/line.h"
#include "overmap/overmapbuffer.h"
#include "player.h"

#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace
{

auto as_player_or_throw( Character &who ) -> player & // *NOPAD*
{
    auto *const p = who.as_player();
    if( p == nullptr ) {
        throw std::runtime_error( "this function needs a player character" );
    }
    return *p;
}

/// Reads a required field of a Lua options table; throws a Lua error naming the field.
template<typename T>
auto required_option( const sol::table &opts, const char *key ) -> T
{
    const auto value = opts.get<sol::optional<T>>( key );
    auto missing = !value;
    if constexpr( std::is_pointer_v<T> ) {
        missing = missing || *value == nullptr;
    }
    if( missing ) {
        throw std::runtime_error( std::string( "missing or invalid option '" ) + key + "'" );
    }
    return *value;
}

/// Like required_option for a TripointBubMs. Reads it through the coord helper:
/// sol::optional<tripoint_bub_ms> silently drops the value on MSVC.
auto required_pos_option( const sol::table &opts, const char *key ) -> tripoint_bub_ms
{
    const sol::object raw = opts[key];
    const auto pos = cata::detail::lua_coords::as_cpp<tripoint_bub_ms>( raw );
    if( !pos ) {
        throw std::runtime_error( std::string( "missing or invalid option '" ) + key + "'" );
    }
    return *pos;
}

auto direction_from_relative_delta( const cata::detail::lua_coords::lua_tripoint_coord &delta ) ->
direction
{
    if( delta.origin != coords::origin::relative ) {
        throw std::runtime_error( "direction_from expects a relative TripointCoord delta" );
    }
    return direction_from( delta.raw );
}

auto overmap_terrain_cardinal_directions() -> std::vector<tripoint_rel_omt>
{
    return std::vector<tripoint_rel_omt> {
        tripoint_rel_omt::north(), tripoint_rel_omt::south(), tripoint_rel_omt::east(),
        tripoint_rel_omt::west(), tripoint_rel_omt::above(), tripoint_rel_omt::below()
    };
}

} // namespace

namespace cata::detail
{

auto reg_game_api_world_helpers( luna::userlib &lib ) -> void
{
    DOC( "Get the global overmap buffer" );
    luna::set_fx( lib, "get_overmap_buffer", []() -> overmapbuffer & { return get_active_overmapbuffer(); } );
    DOC( "Run a built-in examine action at a position." );
    luna::set_fx( lib, "call_builtin_examine",
    []( const std::string & examine_id, Character & who, const tripoint_bub_ms & pos ) -> void {
        iexamine_function_from_string( examine_id )( as_player_or_throw( who ), pos );
    } );
    DOC( "Picks a wild plant at `pos` like the built-in bush and tree examine actions: asks first unless auto-foraging, gives items by survival skill, then turns the plant into other terrain. `opts` fields:  " );
    DOC( "* `item_type` (ItypeId): Item given.  " );
    DOC( "* `new_ter` (TerIntId): Terrain the plant turns into.  " );
    DOC( "* `seeds` (boolean, optional): Also give the `seed_` item of `item_type`. Defaults to false." );
    luna::set_fx( lib, "pick_plant", []( Character & who, const tripoint_bub_ms & pos,
    const sol::table & opts ) -> void {
        plant_examine::pick_plant( as_player_or_throw( who ), pos, {
            .item_type = required_option<itype_id>( opts, "item_type" ),
            .new_ter = required_option<ter_id>( opts, "new_ter" ),
            .seeds = opts.get_or( "seeds", false ),
        } );
    } );
    DOC( "True if `who` can drink `nectar` from a flower: an active proboscis or hummingbird beak, room for its calories, and nothing worn over the mouth." );
    luna::set_fx( lib, "can_drink_nectar", []( Character & who, const item & nectar ) -> bool {
        return plant_examine::can_drink_nectar( as_player_or_throw( who ), nectar );
    } );
    DOC( "Gives `who` one `item_id` from a harvest, dropped at their feet if it doesn't fit or `force_drop` is true. Foraged items may be secretly poisonous or hallucinogenic." );
    luna::set_fx( lib, "handle_harvest", []( Character & who, const itype_id & item_id,
    bool force_drop ) -> void {
        plant_examine::handle_harvest( as_player_or_throw( who ), item_id.str(), force_drop );
    } );
    DOC( "Runs the use action registered as `iuse_id` (built-in or Lua) as if `params.user` used `params.item` at `params.pos`. `params` has the fields of `ItemUseParams`, so a use action can pass its own params on. The item does not need that use action itself. Returns the charges the action used; nothing is deducted from the item." );
    luna::set_fx( lib, "call_iuse",
    []( const std::string & iuse_id, const sol::table & params ) -> int {
        const auto *use = item_controller->get_iuse( iuse_id );
        if( use == nullptr )
        {
            throw std::runtime_error( "unknown use action '" + iuse_id + "'" );
        }
        auto *const who = required_option<Character *>( params, "user" );
        auto *const it = required_option<item *>( params, "item" );
        return use->call( as_player_or_throw( *who ), *it, false, required_pos_option( params, "pos" ) );
    } );

    DOC( "Get direction from a relative tripoint coordinate delta." );
    luna::set_fx( lib, "direction_from", &direction_from_relative_delta );

    DOC( "Get direction name from direction enum" );
    luna::set_fx( lib, "direction_name", []( direction dir ) -> std::string { return direction_name( dir ); } );

    DOC( "Get the six cardinal overmap-terrain direction offsets (N, S, E, W, Up, Down)." );
    luna::set_fx( lib, "six_cardinal_directions", &overmap_terrain_cardinal_directions );
}

} // namespace cata::detail
