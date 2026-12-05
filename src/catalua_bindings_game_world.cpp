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

} // namespace

namespace
{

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
    DOC( "Picks a wild plant like the built-in bush and tree examine actions: asks first unless auto-foraging, gives `item_type` by survival skill (and its `seed_` item when `seeds` is true), then turns the plant into `new_ter`." );
    luna::set_fx( lib, "pick_plant", []( Character & who, const tripoint_bub_ms & pos,
    const itype_id & item_type, const ter_id & new_ter, sol::optional<bool> seeds ) -> void {
        plant_examine::pick_plant( as_player_or_throw( who ), pos, item_type, new_ter, seeds.value_or( false ) );
    } );
    DOC( "True if `who` can drink `nectar` from a flower: an active proboscis or hummingbird beak, room for its calories, and nothing worn over the mouth." );
    luna::set_fx( lib, "can_drink_nectar", []( Character & who, const item & nectar ) -> bool {
        return plant_examine::can_drink_nectar( as_player_or_throw( who ), nectar );
    } );
    DOC( "Gives `who` one `item_id` from a harvest, dropped at their feet if it doesn't fit or `force_drop` is true. Foraged items may be secretly poisonous or hallucinogenic." );
    luna::set_fx( lib, "handle_harvest", []( Character & who, const std::string & item_id,
    bool force_drop ) -> void {
        plant_examine::handle_harvest( as_player_or_throw( who ), item_id, force_drop );
    } );
    DOC( "Runs the use action registered as `iuse_id` (built-in or Lua) on `it`, as if `who` used it at `pos`. The item does not need that use action itself. Returns the charges the action used; nothing is deducted from the item." );
    luna::set_fx( lib, "call_iuse",
    []( const std::string & iuse_id, Character & who, item & it, const tripoint_bub_ms & pos ) -> int {
        const auto *use = item_controller->get_iuse( iuse_id );
        if( use == nullptr )
        {
            throw std::runtime_error( "unknown use action '" + iuse_id + "'" );
        }
        return use->call( as_player_or_throw( who ), it, false, pos );
    } );

    DOC( "Get direction from a relative tripoint coordinate delta." );
    luna::set_fx( lib, "direction_from", &direction_from_relative_delta );

    DOC( "Get direction name from direction enum" );
    luna::set_fx( lib, "direction_name", []( direction dir ) -> std::string { return direction_name( dir ); } );

    DOC( "Get the six cardinal overmap-terrain direction offsets (N, S, E, W, Up, Down)." );
    luna::set_fx( lib, "six_cardinal_directions", &overmap_terrain_cardinal_directions );
}

} // namespace cata::detail
