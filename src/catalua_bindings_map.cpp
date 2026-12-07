#include "artifact_enum_traits.h"
#include "calendar.h"
#include "catalua_bindings.h"
#include "catalua_bindings_coords_common.h"
#include "catalua_bindings_utils.h"
#include "catalua/catalua_coord.h"
#include "catalua_luna.h"
#include "catalua_luna_doc.h"
#include "coordinates.h"
#include "data_vars.h"
#include "utils/detached_ptr.h"
#include "distribution_grid.h"
#include "utils/enum_conversions.h"
#include "enums.h"
#include "game.h"
#include "hsv_color.h"
#include "map/decal.h"
#include "map/field.h"
#include "map/map.h"
#include "map_iterator.h"
#include "map/mapbuffer.h"
#include "mapgen/mapgen_constructor.h"
#include "npc.h"
#include "overmap/overmap.h"
#include "sol/sol.hpp"
#include "sounds.h"
#include "trap.h"
#include "type_id.h"
#include "utils/string_formatter.h"
#include "units_angle.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle.h"
#include "vehicle/vpart_position.h"
#include "weather/weather.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <expected>
#include <iterator>
#include <variant>

LUNA_VAL( wrapped_vehicle, "WrappedVehicle" )

namespace sol
{
template <>
struct is_container<item_stack> : std::false_type {};
template <>
struct is_container<map_stack> : std::false_type {};
} // namespace sol

namespace
{

struct replace_vehicle_options {
    units::angle orientation = 0_degrees;
    int status = -1;
    std::optional<bool> locks = std::nullopt;
};

struct replace_vehicle_target {
    tripoint_bub_ms pos;
    vehicle *veh = nullptr;
    units::angle default_orientation = 0_degrees;
};

struct replace_vehicle_request {
    vproto_id replacement_type;
    replace_vehicle_options options;
    std::optional<bool> locked = std::nullopt;
    std::optional<bool> has_keys = std::nullopt;
};

auto tile_vars_table( const data_vars::data_set *vars, sol::this_state state ) -> sol::table
{
    auto table = sol::state_view( state ).create_table();
    if( vars ) {
        std::ranges::for_each( *vars, [&]( const auto & entry ) { table[entry.first] = entry.second; } );
    }
    return table;
}

auto vehicle_part_with_feature_at( map &m, const tripoint_bub_ms &pos, const std::string &feature,
                                   const bool unbroken ) -> std::optional<vpart_reference>
{
    const auto vp = m.veh_at( pos );
    if( !vp ) {
        return std::nullopt;
    }
    return vp.part_with_feature( feature, unbroken );
}

auto parse_replace_vehicle_options( const sol::table &opts,
                                    const units::angle default_orientation ) -> std::optional<replace_vehicle_options>
{
    auto parsed = replace_vehicle_options{ .orientation = default_orientation };

    const auto orientation_obj = opts.get<sol::optional<sol::object>>( "orientation" );
    if( orientation_obj.has_value() ) {
        if( orientation_obj->is<units::angle>() ) {
            parsed.orientation = orientation_obj->as<units::angle>();
        } else if( orientation_obj->is<int>() ) {
            parsed.orientation = units::from_degrees( orientation_obj->as<int>() );
        } else if( orientation_obj->is<double>() ) {
            parsed.orientation = units::from_degrees( orientation_obj->as<double>() );
        } else {
            return std::nullopt;
        }
    }

    const auto status_obj = opts.get<sol::optional<sol::object>>( "status" );
    if( status_obj.has_value() ) {
        if( status_obj->is<int>() ) {
            parsed.status = status_obj->as<int>();
        } else if( status_obj->is<double>() ) {
            parsed.status = static_cast<int>( status_obj->as<double>() );
        } else {
            return std::nullopt;
        }
    }

    const auto locks_obj = opts.get<sol::optional<sol::object>>( "locks" );
    if( locks_obj.has_value() ) {
        if( locks_obj->is<bool>() ) {
            parsed.locks = locks_obj->as<bool>();
        } else {
            return std::nullopt;
        }
    }

    return parsed;
}

auto get_replace_vehicle_target( const wrapped_vehicle &wrapped ) ->
std::optional<replace_vehicle_target>
{
    if( wrapped.v == nullptr ) {
        return std::nullopt;
    }

    return replace_vehicle_target{
        .pos = wrapped.pos,
        .veh = wrapped.v,
        .default_orientation = wrapped.v->face.dir(),
    };
}

auto get_replace_vehicle_target( map &m,
                                 const tripoint_bub_ms &pos ) -> std::optional<replace_vehicle_target>
{
    const auto vehicles = m.get_vehicles();
    const auto vehicle_it = std::ranges::find_if( vehicles, [&pos]( const wrapped_vehicle & wrapped ) {
        return wrapped.pos == pos;
    } );
    if( vehicle_it == vehicles.end() || vehicle_it->v == nullptr ) {
        return std::nullopt;
    }

    return replace_vehicle_target{
        .pos = vehicle_it->pos,
        .veh = vehicle_it->v,
        .default_orientation = vehicle_it->v->face.dir(),
    };
}

auto make_replace_vehicle_request( const std::string &vehicle_id,
                                   const replace_vehicle_target &target,
                                   const sol::optional<sol::table> &opts ) -> std::optional<replace_vehicle_request>
{
    const auto replacement_type = vproto_id( vehicle_id );
    if( !replacement_type.is_valid() ) {
        return std::nullopt;
    }

    auto options = replace_vehicle_options{ .orientation = target.default_orientation };
    if( opts.has_value() ) {
        const auto parsed_options = parse_replace_vehicle_options( *opts, target.default_orientation );
        if( !parsed_options.has_value() ) {
            return std::nullopt;
        }
        options = *parsed_options;
    }

    return replace_vehicle_request{
        .replacement_type = replacement_type,
        .options = options,
        .locked = options.locks.has_value() && ! *options.locks ? std::optional<bool>( false ) : std::nullopt,
        .has_keys = options.locks.has_value() && ! *options.locks ? std::optional<bool>( true ) : std::nullopt,
    };
}

auto configure_vehicle_locks( vehicle &veh, const replace_vehicle_request &request ) -> void
{
    if( !request.options.locks.has_value() || *request.options.locks ) { return; }

    for( auto index = veh.part_count(); index > 0; --index ) {
        const auto part_index = index - 1;
        if( veh.part_with_feature( part_index, "DOOR_LOCKING", false ) == part_index ) {
            veh.remove_part( part_index );
        }
    }
}

auto configure_vehicle_brake_hold( vehicle &veh ) -> void
{
    auto has_wheels = false;
    auto all_wheels_are_rigid = true;
    for( auto index = 0; index < veh.part_count(); ++index ) {
        if( !veh.part_info( index ).has_flag( VPFLAG_WHEEL ) ) {
            continue;
        }

        has_wheels = true;
        if( std::abs( veh.part_info( index ).wheel_or_rating() - 0.1f ) > 0.001f ) {
            all_wheels_are_rigid = false;
            break;
        }
    }

    if( has_wheels && all_wheels_are_rigid ) {
        veh.toggle_brake_hold();
    }
}

auto replace_vehicle_impl( map &m, const replace_vehicle_target &target,
                           const replace_vehicle_request &request ) -> bool
{
    auto detached_vehicle = m.detach_vehicle( target.veh );
    if( !detached_vehicle ) {
        return false;
    }

    auto *const added_vehicle = m.add_vehicle( request.replacement_type, target.pos,
                                request.options.orientation, -1, request.options.status,
                                true, request.locked, request.has_keys );
    if( added_vehicle == nullptr ) { return false; }

    configure_vehicle_locks( *added_vehicle, request );
    configure_vehicle_brake_hold( *added_vehicle );
    return true;
}

auto replace_mapgen_vehicle_impl( mapgen_constructor &m, vehicle *const target,
                                  const replace_vehicle_request &request ) -> bool
{
    if( target == nullptr ) {
        return false;
    }

    const auto pos = project_remain<coords::omt>( target->abs_ms_location() ).remainder;
    m.destroy_vehicle( target );
    auto *const added_vehicle = m.add_vehicle( request.replacement_type, pos,
                                request.options.orientation, -1, request.options.status,
                                true, request.locked, request.has_keys );
    if( added_vehicle == nullptr ) { return false; }

    configure_vehicle_locks( *added_vehicle, request );
    configure_vehicle_brake_hold( *added_vehicle );
    return true;
}

struct item_stack_lua_it_state {
    item_stack *stack;
    size_t index;

    item_stack_lua_it_state( item_stack &stk )
        : stack( &stk ), index( 0 ) {
    }
};

static std::tuple<sol::object, sol::object>
item_stack_lua_next(
    sol::user<item_stack_lua_it_state &> user_it_state,
    sol::this_state l )
{
    // this gets called
    // to start the first iteration, and every
    // iteration there after

    // the state you passed in item_stack_lua_pairs is argument 1
    // the key value is argument 2, but we do not
    // care about the key value here
    item_stack_lua_it_state &it_state = user_it_state;
    if( it_state.index >= it_state.stack->size() ) {
        // return nil to signify that
        // there's nothing more to work with.
        return std::make_tuple( sol::object( sol::lua_nil ),
                                sol::object( sol::lua_nil ) );
    }
    auto it = it_state.stack->begin();
    std::advance( it, it_state.index );
    item *elem = *it;
    // 2 values are returned (pushed onto the stack):
    // the key and the value
    // the state is left alone
    auto r = std::make_tuple(
                 sol::object( l,  sol::in_place, it_state.index ),
                 sol::object( l, sol::in_place, elem ) );
    // the iterator must be moved forward one before we return
    it_state.index++;
    return r;
}

auto item_stack_lua_pairs( item_stack &stk )
{
    // pairs expects 3 returns:
    // the "next" function on how to advance,
    // the "table" itself or some state,
    // and an initial key value (can be nil)

    // prepare our state
    item_stack_lua_it_state it_state( stk );
    // sol::user is a space/time optimization over regular
    // usertypes, it's incompatible with regular usertypes and
    // stores the type T directly in lua without any pretty
    // setup saves space allocation and a single dereference
    return std::make_tuple( &item_stack_lua_next,
                            sol::user<item_stack_lua_it_state>( std::move( it_state ) ),
                            sol::lua_nil );
}

auto item_stack_lua_length( const item_stack &stk )
{
    return stk.size();
}


item *item_stack_lua_index( item_stack &stk, int i )
{
    --i;
    if( i < 0 || i >= static_cast<int>( stk.size() ) ) {
        return nullptr;
    }
    auto it = stk.begin();
    std::advance( it, i );
    return *it;
}

} // namespace

namespace
{

/// Returns nothing when the key is absent, and an error when it is not a finite number.
auto read_decal_number( const sol::table &options, const char *key )
-> std::expected<std::optional<double>, std::monostate>
{
    const sol::object value = options[key];
    if( !value.valid() || value.is<sol::lua_nil_t>() ) { return std::nullopt; }
    if( value.get_type() != sol::type::number || !std::isfinite( value.as<double>() ) ) {
        return std::unexpected( std::monostate{} );
    }
    return value.as<double>();
}

/// `RGBColor::try_parse` returns a blank color for bad hex and a random one for `!` patterns, so
/// both are checked here first.
auto parse_decal_tint( const std::string &text ) -> std::optional<RGBColor>
{
    if( text.starts_with( "!" ) ) { return std::nullopt; }
    if( text.starts_with( "#" ) ) {
        const auto digits = std::string_view( text ).substr( 1 );
        const auto size_ok = digits.size() == 3 || digits.size() == 4 || digits.size() == 6 ||
                             digits.size() == 8;
        const auto is_hex = []( const unsigned char c ) { return std::isxdigit( c ) != 0; };
        if( !size_ok || !std::ranges::all_of( digits, is_hex ) ) { return std::nullopt; }
    }
    return RGBColor::try_parse( text );
}

/// Returns nothing if the value is not one of the `DecalLayer` values.
auto read_decal_layer( const sol::object &value ) -> std::optional<decal_layer>
{
    if( value.get_type() != sol::type::number ) { return std::nullopt; }
    const auto number = value.as<double>();
    constexpr auto end = static_cast<double>( decal_layer::num_layers );
    if( !( number >= 0 && number < end ) || number != std::floor( number ) ) { return std::nullopt; }
    return static_cast<decal_layer>( static_cast<int>( number ) );
}

/// Reads the optional layer of the removal functions. No argument selects all layers. A nil is
/// rejected, because a misspelled `DecalLayer` name is nil and must not remove every layer.
auto read_removal_layer( const sol::variadic_args &args, decal_filter &filter ) -> bool
{
    if( args.size() == 0 ) { return true; }
    if( args.size() > 1 ) { return false; }
    filter.layer = read_decal_layer( args.get<sol::object>( 0 ) );
    return filter.layer.has_value();
}

/// Copies the `add_decal_at` options into `out`. Returns false if an option is not valid.
auto read_decal_options( const sol::table &options, decal &out ) -> bool
{
    constexpr auto known_keys = std::array<std::string_view, 4> { "offset_x", "offset_y", "rotation", "tint" };
    for( const auto &[key, value] : options ) {
        if( key.get_type() != sol::type::string ||
            !std::ranges::contains( known_keys, key.as<std::string_view>() ) ) {
            return false;
        }
    }
    constexpr auto limit = static_cast<double>( decals::max_offset );
    const auto x = read_decal_number( options, "offset_x" );
    const auto y = read_decal_number( options, "offset_y" );
    const auto rotation = read_decal_number( options, "rotation" );
    if( !x || !y || !rotation ) { return false; }
    const auto offset_x = x->value_or( 0.0 );
    const auto offset_y = y->value_or( 0.0 );
    if( std::abs( offset_x ) > limit || std::abs( offset_y ) > limit ) { return false; }
    out.offset = point( std::lround( offset_x ), std::lround( offset_y ) );

    // Any full turns are dropped, so -90 means 270.
    const auto degrees = std::fmod( rotation->value_or( 0.0 ), 360.0 );
    if( std::fmod( degrees, 45.0 ) != 0.0 ) { return false; }
    out.rotation = ( static_cast<int>( degrees ) + 360 ) % 360;

    const sol::object tint = options["tint"];
    if( tint.valid() && !tint.is<sol::lua_nil_t>() ) {
        if( tint.get_type() != sol::type::string ) { return false; }
        out.tint = parse_decal_tint( tint.as<std::string>() );
        if( !out.tint ) { return false; }
    }
    return true;
}

} // namespace

void cata::detail::reg_map( sol::state &lua )
{
    {
        auto ut = luna::new_usertype<wrapped_vehicle>( lua, luna::no_bases, luna::no_constructor );

        DOC( "Returns the vehicle origin tile in local map-square coordinates." );
        luna::set_fx( ut, "pos", []( const wrapped_vehicle & wrapped ) -> tripoint_bub_ms { return wrapped.pos; } );
        DOC( "Returns true if the wrapped vehicle still exists, false if the handle is invalid (e.g. the vehicle was destroyed)." );
        luna::set_fx( ut, "is_valid", []( const wrapped_vehicle & wrapped ) -> bool { return wrapped.v != nullptr; } );
        DOC( "Returns the vehicle prototype id string." );
        luna::set_fx( ut, "type", []( const wrapped_vehicle & wrapped ) -> std::string {
            if( wrapped.v == nullptr ) { return ""; }
            return wrapped.v->type.str();
        } );
        DOC( "Returns the vehicle's display name, or an empty string if the handle is invalid." );
        luna::set_fx( ut, "name", []( const wrapped_vehicle & wrapped ) -> std::string {
            if( wrapped.v == nullptr ) { return ""; }
            return wrapped.v->name;
        } );
        DOC( "Returns the vehicle's facing in degrees (0 = east, 90 = north), or 0 if the handle is invalid." );
        luna::set_fx( ut, "facing", []( const wrapped_vehicle & wrapped ) -> double {
            if( wrapped.v == nullptr ) { return 0.0; }
            return units::to_degrees( wrapped.v->face.dir() );
        } );
        DOC( "Returns true if the vehicle is locked, false otherwise (also false if the handle is invalid)." );
        luna::set_fx( ut, "is_locked", []( const wrapped_vehicle & wrapped ) -> bool {
            if( wrapped.v == nullptr ) { return false; }
            return wrapped.v->is_locked;
        } );
        DOC( "Locks or unlocks the vehicle. Does nothing if the handle is invalid." );
        luna::set_fx( ut, "set_locked", []( wrapped_vehicle & wrapped, const bool locked ) {
            if( wrapped.v == nullptr ) { return; }
            wrapped.v->is_locked = locked;
        } );
        DOC( "Returns the charges of the given fuel type left in the vehicle (e.g. ItypeId.new(\"battery\")), or 0 if the handle is invalid." );
        luna::set_fx( ut, "fuel_left", []( const wrapped_vehicle & wrapped, const itype_id & fuel ) -> int {
            if( wrapped.v == nullptr ) { return 0; }
            return wrapped.v->fuel_left( fuel );
        } );
        DOC( "Drains up to `amount` charges of the given fuel type from the vehicle. Returns the charges actually drained." );
        luna::set_fx( ut, "drain_fuel", []( const wrapped_vehicle & wrapped, const itype_id & fuel,
        const int amount ) -> int {
            if( wrapped.v == nullptr ) { return 0; }
            return wrapped.v->drain( fuel, amount );
        } );
        DOC( "Drains up to `amount` charges from the onboard batteries. Returns the charges actually drained." );
        luna::set_fx( ut, "drain_batteries", []( const wrapped_vehicle & wrapped,
        const int amount ) -> int {
            if( wrapped.v == nullptr ) { return 0; }
            return wrapped.v->drain( itype_id( "battery" ), amount );
        } );
        DOC( "Charges the onboard batteries by up to `amount`. Returns the charges actually added." );
        luna::set_fx( ut, "charge_batteries", []( const wrapped_vehicle & wrapped,
        const int amount ) -> int {
            if( wrapped.v == nullptr ) { return 0; }
            return wrapped.v->charge_battery( amount, false );
        } );
    }

    // Register 'map' class to be used in Lua
    {
        sol::usertype<map> ut = luna::new_usertype<map>( lua, luna::no_bases, luna::no_constructor );

        DOC( "Convert bubble coordinates to absolute coordinates." );
        luna::set_fx( ut, "bub_to_abs",
                      sol::overload(
        []( const map &, const tripoint_bub_ms & pos ) -> tripoint_abs_ms {
            return bub_to_abs( pos );
        },
        []( const map &, const tripoint_bub_sm & pos ) -> tripoint_abs_sm {
            return bub_to_abs( pos );
        } ) );
        DOC( "Convert absolute coordinates to bubble coordinates." );
        luna::set_fx( ut, "abs_to_bub",
                      sol::overload(
        []( const map &, const tripoint_abs_ms & pos ) -> tripoint_bub_ms {
            return abs_to_bub( pos );
        },
        []( const map &, const tripoint_abs_sm & pos ) -> tripoint_bub_sm {
            return abs_to_bub( pos );
        } ) );
        DOC( "Returns the dimension id currently bound to this map. Empty string means the overworld." );
        luna::set_fx( ut, "get_bound_dimension", []( const map & m ) -> std::string {
            return m.get_bound_dimension().str();
        } );
        DOC( "Returns whether a local map position lies outside the current dimension bounds." );
        luna::set_fx( ut, "is_out_of_bounds", []( const map & m, const tripoint_bub_ms & p ) -> bool {
            return m.get_mapbuffer().is_outside_pocket_dimension_bounds( map_local_to_abs( m, p ) );
        } );

        luna::set_fx( ut, "get_map_size_in_submaps", &map::getmapsize );
        DOC( "In map squares" );
        luna::set_fx( ut, "get_map_size", []( const map & m ) -> int { return m.getmapsize() * SEEX; } );
        luna::set_fx( ut, "ambient_light_at", []( map & m, tripoint_bub_ms p ) { return m.ambient_light_at( p ); } );
        DOC( "Get the local ambient temperature in degrees Celsius at a map-square position." );
        luna::set_fx( ut, "get_temperature_c",
        []( const map &, const tripoint_bub_ms & p ) -> double {
            return units::to_celsius<double>( get_weather().get_temperature( bub_to_abs( p ) ) );
        } );

        DOC( "Forcibly places an npc using a template at a position on the map. Returns the npc." );
        luna::set_fx( ut, "place_npc", []( map & m, tripoint_bub_ms p, std::string id_str ) -> npc * {
            character_id char_id = m.place_npc( p, string_id<npc_template>( id_str ), true );
            return g->find_npc( char_id );
        } );

        DOC( "Creates a new item at a position on the map." );
        DOC( "`count` sets the item's charges, not the number of items: exactly one item is created." );
        DOC( "For stackable (count-by-charges) items such as ammo, `count` is the stack size. For non-stackable items, pass a negative value (e.g. -1), since a positive one is still applied as charges. Tools spawned with a negative value get their default charges." );
        DOC( "Returns nil. Use gapi.create_item and Map:add_item to modify before placement." );
        luna::set_fx( ut, "create_item_at", []( map & m, const tripoint_bub_ms & p, const itype_id & itype,
        int count ) -> void {
            auto new_item = item::spawn( itype, calendar::turn, count );
            m.add_item_or_charges( p, std::move( new_item ) );
        } );

        DOC( "Spawns a random artifact at a position on the map." );
        luna::set_fx( ut, "spawn_artifact_at", []( map & m, const tripoint_bub_ms & p ) -> void {
            m.spawn_artifact( p );
        } );

        DOC( "Spawns a natural artifact at a position on the map. Omit `property` to choose one at random." );
        luna::set_fx( ut, "spawn_natural_artifact_at", []( map & m, const tripoint_bub_ms & p,
        sol::optional<std::string> property ) -> void {
            const auto prop = property && !property->empty()
            ? io::string_to_enum<artifact_natural_property>( *property )
            : ARTPROP_NULL;
            m.spawn_natural_artifact( p, prop );
        } );

        DOC( "Creates a new corpse at a position on the map. You can skip `Opt` ones by omitting them or passing `nil`. `MonsterTypeId` specifies which monster's body it is, `TimePoint` indicates when it died, `string` gives it a custom name, and `int` determines the revival time if the monster has the `REVIVES` flag." );
        luna::set_fx( ut, "create_corpse_at", []( map & m, const tripoint_bub_ms & p,
                      sol::optional<mtype_id> mtype,
                      sol::optional<time_point> turn, sol::optional<std::string> name,
        sol::optional<int> upgrade_time ) -> void {
            mtype_id the_id = mtype.value_or( mtype_id::NULL_ID() );
            time_point the_tp = turn.value_or( calendar::turn );
            std::string the_name = name.value_or( "" );
            int the_upgrade = upgrade_time.value_or( -1 );

            detached_ptr<item> new_corpse = item::make_corpse( the_id, the_tp, the_name, the_upgrade );
            m.add_item_or_charges( p, std::move( new_corpse ) );
        } );

        luna::set_fx( ut, "has_items_at", sol::overload(
        []( const map & m, const tripoint_bub_ms & p ) -> bool {
            return m.has_items( p );
        },
        []( const map & m, const tripoint & p ) -> bool {
            return m.has_items( tripoint_bub_ms( p ) );
        } ) );
        luna::set_fx( ut, "remove_item_at", sol::overload(
        []( map & m, const tripoint_bub_ms & p, item * it ) -> void {
            m.i_rem( p, it );
        },
        []( map & m, const tripoint & p, item * it ) -> void {
            m.i_rem( tripoint_bub_ms( p ), it );
        } ) );

        DOC( "Removes an item from the map and returns it as a detached_ptr. The item is now owned by Lua - store it in a table to keep it alive, or let it be GC'd to destroy it. Use add_item to place it back on a map." );
        luna::set_fx( ut, "detach_item_at", sol::overload(
        []( map & m, const tripoint_bub_ms & p, item * it ) -> detached_ptr<item> {
            return m.i_rem( p, it );
        },
        []( map & m, const tripoint & p, item * it ) -> detached_ptr<item> {
            return m.i_rem( tripoint_bub_ms( p ), it );
        } ) );

        DOC( "Places a detached item onto the map. Returns nil on success (item now owned by map), or returns the item back if placement failed." );
        luna::set_fx( ut, "add_item", sol::overload(
        []( map & m, const tripoint_bub_ms & p, detached_ptr<item> &it ) -> detached_ptr<item> {
            return m.add_item_or_charges( p, std::move( it ) );
        },
        []( map & m, const tripoint & p, detached_ptr<item> &it ) -> detached_ptr<item> {
            return m.add_item_or_charges( tripoint_bub_ms( p ), std::move( it ) );
        } ) );
        luna::set_fx( ut, "clear_items_at", sol::overload(
                          []( map & m, const tripoint_bub_ms & p ) -> void { m.i_clear( p ); },
                          []( map & m, const tripoint & p ) -> void { m.i_clear( tripoint_bub_ms( p ) ); } ) );

        luna::set_fx( ut, "get_items_at", sol::overload(
        []( map & m, const tripoint_bub_ms & p ) {
            return m.i_at( p );
        },
        []( map & m, const tripoint & p ) {
            return m.i_at( tripoint_bub_ms( p ) );
        } ) );
        luna::set_fx( ut, "get_items_in_radius", []( map & m, const tripoint_bub_ms & p,
        int radius ) -> std::vector<map_stack> {
            std::vector<map_stack> items;
            for( const auto pt : m.points_in_radius( p, radius ) )
            {
                items.push_back( m.i_at( pt ) );
            }
            return items;
        } );

        DOC( "Returns all points within a radius from the center point. `radiusz` defaults to 0." );
        luna::set_fx( ut, "points_in_radius", []( const map & m, const tripoint_bub_ms & center,
        int radius, sol::optional<int> radiusz ) -> std::vector<tripoint_bub_ms> {
            auto points = std::vector<tripoint_bub_ms>{};
            std::ranges::copy( m.points_in_radius( center, radius, radiusz.value_or( 0 ) ),
                               std::back_inserter( points ) );
            return points;
        } );

        DOC( "Returns every vehicle currently on the map." );
        luna::set_fx( ut, "get_vehicles", []( map & m ) -> std::vector<wrapped_vehicle> { return m.get_vehicles(); } );

        const auto has_vehicle_part_with_feature_at_lua = []( map & m, const tripoint_bub_ms & pos,
        const std::string & feature, sol::optional<bool> unbroken ) -> bool {
            return vehicle_part_with_feature_at( m, pos, feature, unbroken.value_or( true ) ).has_value();
        };
        DOC( "Returns whether a vehicle at this position has an available part with the given feature." );
        luna::set_fx( ut, "has_vehicle_part_with_feature_at", has_vehicle_part_with_feature_at_lua );

        const auto get_vehicle_fuel_left_at_lua = []( map & m, const tripoint_bub_ms & pos,
        const std::string & feature, const itype_id & fuel, sol::optional<bool> recurse ) -> int {
            const auto part = vehicle_part_with_feature_at( m, pos, feature, true );
            return part ? part->vehicle().fuel_left( fuel, recurse.value_or( false ) ) : 0;
        };
        DOC( "Returns the vehicle's available fuel charges when the position has a part with the given feature." );
        luna::set_fx( ut, "get_vehicle_fuel_left_at", get_vehicle_fuel_left_at_lua );

        const auto drain_vehicle_fuel_at_lua = []( map & m, const tripoint_bub_ms & pos,
        const std::string & feature, const itype_id & fuel, const int amount ) -> int {
            const auto part = vehicle_part_with_feature_at( m, pos, feature, true );
            return part ? part->vehicle().drain( fuel, amount ) : 0;
        };
        DOC( "Drains fuel charges from the vehicle when the position has a part with the given feature. Returns the charges drained." );
        luna::set_fx( ut, "drain_vehicle_fuel_at", drain_vehicle_fuel_at_lua );

        DOC( "Replaces a specific vehicle with a different prototype at the same origin tile.  " );
        DOC( "Returns false if the vehicle id or an option is invalid.  " );
        DOC( "Pass an optional table with keys:  " );
        DOC( "* `orientation` (Angle or number, optional): Facing of the new vehicle, as an Angle or in degrees. Defaults to the old vehicle's facing.  " );
        DOC( "* `status` (integer, optional): Initial damage. -1 is light damage, 0 is undamaged, 1 is disabled (destroyed tires or engine). Defaults to -1.  " );
        DOC( "* `locks` (boolean, optional): If false, removes locking door parts and spawns the vehicle unlocked with keys. Otherwise locks follow the normal spawn rules." );
        luna::set_fx( ut, "replace_vehicle", sol::overload(
                          []( map & m, const wrapped_vehicle & wrapped, const std::string & vehicle_id,
        sol::optional<sol::table> opts ) -> bool {
            const auto target = get_replace_vehicle_target( wrapped );
            if( !target.has_value() ) { return false; }

            const auto request = make_replace_vehicle_request( vehicle_id, *target, opts );
            if( !request.has_value() ) { return false; }

            return replace_vehicle_impl( m, *target, *request );
        },
        []( map & m, const tripoint_bub_ms & pos, const std::string & vehicle_id,
            sol::optional<sol::table> opts ) -> bool {
            const auto target = get_replace_vehicle_target( m, pos );
            if( !target.has_value() ) { return false; }

            const auto request = make_replace_vehicle_request( vehicle_id, *target, opts );
            if( !request.has_value() ) { return false; }

            return replace_vehicle_impl( m, *target, *request );
        } ) );

        DOC( "Moves an item from one position to another, preserving all item state including contents." );
        luna::set_fx( ut, "move_item_to", []( map & m, const tripoint_bub_ms & from, item * it,
        const tripoint_bub_ms & to ) -> void {
            detached_ptr<item> detached = m.i_rem( from, it );
            if( detached )
            {
                m.add_item_or_charges( to, std::move( detached ) );
            }
        } );

        luna::set_fx( ut, "has_flag_at",
                      sol::resolve<bool( const std::string &, const tripoint_bub_ms & ) const>( &map::has_flag ) );

        luna::set_fx( ut, "has_ter_flag_at",
                      sol::resolve<bool( const std::string &, const tripoint_bub_ms & ) const>( &map::has_flag_ter ) );
        luna::set_fx( ut, "get_ter_at", sol::resolve<ter_id( const tripoint_bub_ms & )const>( &map::ter ) );
        luna::set_fx( ut, "set_ter_at",
                      sol::resolve<bool( const tripoint_bub_ms &, const ter_id & )>( &map::ter_set ) );
        luna::set_fx( ut, "has_furn_flag_at",
                      sol::resolve<bool( const std::string &, const tripoint_bub_ms & ) const>( &map::has_flag_furn ) );
        luna::set_fx( ut, "get_furn_at",
                      sol::resolve<furn_id( const tripoint_bub_ms & )const>( &map::furn ) );
        luna::set_fx( ut, "set_furn_at", []( map & m, const tripoint_bub_ms & p, const furn_id & id ) { m.furn_set( p, id ); } );
        DOC( "Returns a furniture variable at the position, or `default` (empty string if omitted) when it is not set." );
        luna::set_fx( ut, "get_furn_var_at", []( const map & m, const tripoint_bub_ms & p,
        const std::string & key, sol::optional<std::string> default_value ) -> std::string {
            const auto *vars = m.furn_vars( p );
            return vars ? vars->get( key, default_value.value_or( "" ) ) : default_value.value_or( "" );
        } );
        DOC( "Sets a furniture variable at the position. Returns false if the position is out of bounds." );
        luna::set_fx( ut, "set_furn_var_at", []( map & m, const tripoint_bub_ms & p,
        const std::string & key, const std::string & value ) -> bool {
            auto *vars = m.furn_vars( p );
            if( !vars ) { return false; }
            vars->set( key, value );
            return true;
        } );
        DOC( "Returns whether a furniture variable is set at the position." );
        luna::set_fx( ut, "has_furn_var_at", []( const map & m, const tripoint_bub_ms & p,
        const std::string & key ) -> bool {
            const auto *vars = m.furn_vars( p );
            return vars && vars->contains( key );
        } );
        DOC( "Returns all furniture variables at the position as a table mapping each name to its value." );
        luna::set_fx( ut, "get_furn_vars_table_at", []( const map & m, const tripoint_bub_ms & p,
        sol::this_state state ) { return tile_vars_table( m.furn_vars( p ), state ); } );
        DOC( "Removes a furniture variable at the position. Returns whether a variable was removed." );
        luna::set_fx( ut, "erase_furn_var_at", []( map & m, const tripoint_bub_ms & p,
        const std::string & key ) -> bool {
            auto *vars = m.furn_vars( p );
            if( !vars || !vars->contains( key ) ) { return false; }
            vars->erase( key );
            return true;
        } );

        DOC( "Returns a terrain variable at the position, or `default` (empty string if omitted) when it is not set." );
        luna::set_fx( ut, "get_ter_var_at", []( const map & m, const tripoint_bub_ms & p,
        const std::string & key, sol::optional<std::string> default_value ) -> std::string {
            const auto *vars = m.ter_vars( p );
            return vars ? vars->get( key, default_value.value_or( "" ) ) : default_value.value_or( "" );
        } );
        DOC( "Sets a terrain variable at the position. Returns false if the position is out of bounds." );
        luna::set_fx( ut, "set_ter_var_at", []( map & m, const tripoint_bub_ms & p,
        const std::string & key, const std::string & value ) -> bool {
            auto *vars = m.ter_vars( p );
            if( !vars ) { return false; }
            vars->set( key, value );
            return true;
        } );
        DOC( "Returns whether a terrain variable is set at the position." );
        luna::set_fx( ut, "has_ter_var_at", []( const map & m, const tripoint_bub_ms & p,
        const std::string & key ) -> bool {
            const auto *vars = m.ter_vars( p );
            return vars && vars->contains( key );
        } );
        DOC( "Returns all terrain variables at the position as a table mapping each name to its value." );
        luna::set_fx( ut, "get_ter_vars_table_at", []( const map & m, const tripoint_bub_ms & p,
        sol::this_state state ) { return tile_vars_table( m.ter_vars( p ), state ); } );
        DOC( "Removes a terrain variable at the position. Returns whether a variable was removed." );
        luna::set_fx( ut, "erase_ter_var_at", []( map & m, const tripoint_bub_ms & p,
        const std::string & key ) -> bool {
            auto *vars = m.ter_vars( p );
            if( !vars || !vars->contains( key ) ) { return false; }
            vars->erase( key );
            return true;
        } );

        luna::set_fx( ut, "has_field_at",
                      []( const map & m, const tripoint_bub_ms & p, const field_type_id & fid ) -> bool { return !!m.field_at( p ).find_field( fid ); } );
        luna::set_fx( ut, "get_field_int_at", &map::get_field_intensity );
        luna::set_fx( ut, "get_field_age_at", &map::get_field_age );
        luna::set_fx( ut, "mod_field_int_at", &map::mod_field_intensity );
        luna::set_fx( ut, "mod_field_age_at", &map::mod_field_age );
        luna::set_fx( ut, "set_field_int_at", &map::set_field_intensity );
        luna::set_fx( ut, "set_field_age_at", &map::set_field_age );
        luna::set_fx( ut, "add_field_at", []( map & m, const tripoint_bub_ms & p, const field_type_id & fid,
        int intensity, const time_duration & age ) -> bool {
            return m.add_field( p, fid, intensity, age );
        } );
        luna::set_fx( ut, "remove_field_at", &map::remove_field );
        luna::set_fx( ut, "get_field_ids_at", []( const map & m,
        const tripoint_bub_ms & p ) -> std::vector<field_type_id> {
            auto field_ids = std::vector<field_type_id>{};
            const auto &fields = m.field_at( p );
            for( const auto &[field_id, entry] : fields )
            {
                static_cast<void>( entry );
                field_ids.push_back( field_id );
            }
            return field_ids;
        } );
        luna::set_fx( ut, "get_field_name_at", []( map & m, const tripoint_bub_ms & p,
        const field_type_id & fid ) -> std::string {
            field_entry *fe = m.get_field( p, fid );
            return fe ? fe->name() : std::string();
        } );
        DOC( "Adds a cosmetic sprite to a tile. `tile_id` is a tile in the active tileset, usually added with `mod_tileset`.  " );
        DOC( "Optional arguments: a `DecalLayer` (nil means `GROUND`), then a table with `offset_x` and `offset_y` (tileset pixels), `rotation` (clockwise degrees, a multiple of 45), `tint` (color name or `#rrggbb`).  " );
        DOC( "Returns false if the tile is not loaded, an argument or option is not valid, or an identical decal is already there." );
        luna::set_fx( ut, "add_decal_at", []( map & m, const tripoint_bub_ms & p,
                                              const std::string & tile_id,
        sol::variadic_args args ) -> bool {
            if( args.size() > 2 ) { return false; }
            auto new_decal = decal{ .tile_id = tile_id };
            if( args.size() > 0 && args.get_type( 0 ) != sol::type::lua_nil )
            {
                const auto layer = read_decal_layer( args.get<sol::object>( 0 ) );
                if( !layer ) { return false; }
                new_decal.layer = *layer;
            }
            if( args.size() > 1 && args.get_type( 1 ) != sol::type::lua_nil )
            {
                if( args.get_type( 1 ) != sol::type::table ||
                    !read_decal_options( args.get<sol::table>( 1 ), new_decal ) ) { return false; }
            }
            return decals::add( m, p, new_decal );
        } );
        DOC( "Removes the decals with this tile id from a tile. Give a `DecalLayer` to limit it to one layer.  " );
        DOC( "Returns the number removed. A nil or invalid layer removes nothing." );
        luna::set_fx( ut, "remove_decal_at", []( map & m, const tripoint_bub_ms & p,
                      const std::string & tile_id,
        sol::variadic_args args ) -> int {
            auto filter = decal_filter{ .tile_id = tile_id };
            if( !read_removal_layer( args, filter ) ) { return 0; }
            return decals::remove( m, p, filter );
        } );
        DOC( "Removes all decals from a tile. Give a `DecalLayer` to limit it to one layer.  " );
        DOC( "Returns the number removed. A nil or invalid layer removes nothing." );
        luna::set_fx( ut, "clear_decals_at", []( map & m, const tripoint_bub_ms & p,
        sol::variadic_args args ) -> int {
            auto filter = decal_filter{};
            if( !read_removal_layer( args, filter ) ) { return 0; }
            return decals::remove( m, p, filter );
        } );
        DOC( "Returns the decals on a tile, bottom first, as an array of `{ tile_id, layer, offset_x, offset_y, rotation, tint }`. `tint` is `#rrggbbaa` or nil." );
        luna::set_fx( ut, "get_decals_at", []( const map & m, const tripoint_bub_ms & p,
        sol::this_state state ) -> sol::table {
            auto lua = sol::state_view( state );
            auto result = lua.create_table();
            for( const auto &d : decals::at( m, p ) )
            {
                auto entry = lua.create_table_with( "tile_id", d.tile_id, "layer", d.layer,
                                                    "offset_x", d.offset.x, "offset_y", d.offset.y,
                                                    "rotation", d.rotation );
                if( d.tint ) {
                    entry["tint"] = string_format( "#%02x%02x%02x%02x", d.tint->r, d.tint->g,
                                                   d.tint->b, d.tint->a );
                }
                result.add( entry );
            }
            return result;
        } );

        luna::set_fx( ut, "get_trap_at", []( map & m, const tripoint_bub_ms & p ) -> trap_id { return m.tr_at( p ).loadid; } );
        DOC( "Set a trap at a position on the map. It can also replace existing trap, even with `trap_null`." );
        luna::set_fx( ut, "set_trap_at", &map::trap_set );
        DOC( "Disarms a trap using your skills and stats, with consequences depending on success or failure." );
        luna::set_fx( ut, "disarm_trap_at", &map::disarm_trap );
        DOC( "Simpler version of `set_trap_at` with `trap_null`." );
        luna::set_fx( ut, "remove_trap_at", &map::remove_trap );

        luna::set_fx( ut, "is_outside",
                      sol::resolve<bool( const tripoint_bub_ms & ) const>( &map::is_outside ) );
        // Actually sheltered or in sunlight doesn't need map, but it's convenient to have it here
        luna::set_fx( ut, "is_sheltered", []( map &, const tripoint_bub_ms & pos ) -> bool { return g->is_sheltered( pos ); } );

        luna::set_fx( ut, "is_in_sunlight", []( map &, const tripoint_bub_ms & pos ) -> bool { return g->is_in_sunlight( pos ); } );

        // Mapgen stuffs

        luna::set_fx( ut, "is_ot_match", []( std::string ref, oter_id & id, ot_match_type match ) -> bool { return is_ot_match( ref, id, match ); } );
        luna::set_fx( ut, "draw_fill_background", []( map & m, std::string ref ) { m.draw_fill_background( ter_id( ref ) ); } );
        luna::set_fx( ut, "place_spawns", []( map & m, std::string id, int chance, tripoint_bub_ms topleft,
        tripoint_bub_ms bottomright, float density, bool single ) { m.place_spawns( mongroup_id( id ), chance, topleft, bottomright, density, single ); } );
        luna::set_fx( ut, "place_items", []( map & m, std::string id, int chance, tripoint_bub_ms topleft,
        tripoint_bub_ms bottomright, bool onflat ) { m.place_items( item_group_id( id ), chance, topleft, bottomright, onflat, calendar::start_of_cataclysm ); } );
        luna::set_fx( ut, "rotate", []( map & m, int turns ) { m.rotate( turns ); } );
        luna::set_fx( ut, "make_rubble", []( map & m, tripoint_bub_ms point, furn_id & fid, ter_id & tid ) { m.make_rubble( point, fid, tid ); } );
        luna::set_fx( ut, "destroy", []( map & m, tripoint_bub_ms point ) { m.destroy( point ); } );
        luna::set_fx( ut, "set_temperature", []( map & m, tripoint_bub_ms point, int temp ) { m.set_temperature( point, temp ); } );
    }

    // Register mapgen constructor surface to be used in Lua mapgen hooks.
    {
        sol::usertype<mapgen_constructor> ut =
            luna::new_usertype<mapgen_constructor>( lua, luna::no_bases, luna::no_constructor );

        DOC( "Forcibly places an npc using a template at a position on the mapgen surface. Returns the npc." );
        luna::set_fx( ut, "place_npc", []( mapgen_constructor & m, point_omt_ms p,
        std::string id_str ) -> npc * {
            character_id char_id = m.place_npc( p, string_id<npc_template>( id_str ), true );
            return g->find_npc( char_id );
        } );

        DOC( "Creates a new item at a position on the mapgen surface." );
        DOC( "`count` sets the item's charges, not the number of items: exactly one item is created." );
        DOC( "For stackable (count-by-charges) items such as ammo, `count` is the stack size. For non-stackable items, pass a negative value (e.g. -1), since a positive one is still applied as charges. Tools spawned with a negative value get their default charges." );
        luna::set_fx( ut, "create_item_at", []( mapgen_constructor & m, const point_omt_ms & p,
        const itype_id & itype, int count ) -> void {
            auto new_item = item::spawn( itype, calendar::turn, count );
            m.add_item_or_charges( p, std::move( new_item ) );
        } );

        luna::set_fx( ut, "create_corpse_at", []( mapgen_constructor & m, const point_omt_ms & p,
                      sol::optional<mtype_id> mtype,
                      sol::optional<time_point> turn, sol::optional<std::string> name,
        sol::optional<int> upgrade_time ) -> void {
            mtype_id the_id = mtype.value_or( mtype_id::NULL_ID() );
            time_point the_tp = turn.value_or( calendar::turn );
            std::string the_name = name.value_or( "" );
            int the_upgrade = upgrade_time.value_or( -1 );

            detached_ptr<item> new_corpse = item::make_corpse( the_id, the_tp, the_name, the_upgrade );
            m.add_item_or_charges( p, std::move( new_corpse ) );
        } );

        luna::set_fx( ut, "add_item", []( mapgen_constructor & m, const point_omt_ms & p,
        detached_ptr<item> &it ) -> detached_ptr<item> {
            return m.add_item_or_charges( p, std::move( it ) );
        } );
        luna::set_fx( ut, "clear_items_at", []( mapgen_constructor & m, const point_omt_ms & p ) -> void { m.i_clear( p ); } );

        luna::set_fx( ut, "get_items_at", []( mapgen_constructor & m, const point_omt_ms & p ) {
            return m.i_at( p );
        } );
        luna::set_fx( ut, "get_items_in_radius", []( mapgen_constructor & m,
        const point_omt_ms & p, int radius ) -> std::vector<map_stack> {
            std::vector<map_stack> items;
            for( const auto pt : m.points_in_radius( p, radius ) )
            {
                items.push_back( m.i_at( pt ) );
            }
            return items;
        } );

        luna::set_fx( ut, "points_in_radius", []( const mapgen_constructor & m,
        const point_omt_ms & center, int radius ) -> std::vector<point_omt_ms> {
            auto points = std::vector<point_omt_ms>{};
            std::ranges::copy( m.points_in_radius( center, radius ),
                               std::back_inserter( points ) );
            return points;
        } );

        luna::set_fx( ut, "get_vehicles",
                      []( mapgen_constructor & m ) -> std::vector<vehicle *> { return m.get_vehicles(); } );
        DOC( "Replaces a vehicle spawned by mapgen with a different prototype at the same position.  " );
        DOC( "Returns false if the vehicle id or an option is invalid.  " );
        DOC( "Pass an optional table with keys:  " );
        DOC( "* `orientation` (Angle or number, optional): Facing of the new vehicle, as an Angle or in degrees. Defaults to the old vehicle's facing.  " );
        DOC( "* `status` (integer, optional): Initial damage. -1 is light damage, 0 is undamaged, 1 is disabled (destroyed tires or engine). Defaults to -1.  " );
        DOC( "* `locks` (boolean, optional): If false, removes locking door parts and spawns the vehicle unlocked with keys. Otherwise locks follow the normal spawn rules." );
        luna::set_fx( ut, "replace_vehicle", []( mapgen_constructor & m, vehicle * target,
        const std::string & vehicle_id, const sol::optional<sol::table> &opts ) -> bool {
            if( target == nullptr )
            {
                return false;
            }
            const auto replacement = make_replace_vehicle_request( vehicle_id, replace_vehicle_target{
                .pos = tripoint_bub_ms::zero(),
                .veh = target,
                .default_orientation = target->face.dir(),
            }, opts );
            if( !replacement.has_value() )
            {
                return false;
            }
            return replace_mapgen_vehicle_impl( m, target, *replacement );
        } );

        luna::set_fx( ut, "get_map_size_in_submaps", []( const mapgen_constructor & ) -> int {
            return 2;
        } );
        luna::set_fx( ut, "get_map_size", []( const mapgen_constructor & ) -> int {
            return SEEX * 2;
        } );

        luna::set_fx( ut, "has_flag_at",
        []( const mapgen_constructor & m, const std::string & flag, const point_omt_ms & p ) {
            return m.has_flag( flag, p );
        } );
        luna::set_fx( ut, "has_ter_flag_at",
        []( const mapgen_constructor & m, const std::string & flag, const point_omt_ms & p ) {
            return m.has_flag_ter( flag, p );
        } );
        luna::set_fx( ut, "get_ter_at",
        []( const mapgen_constructor & m, const point_omt_ms & p ) { return m.ter( p ); } );
        luna::set_fx( ut, "set_ter_at",
        []( mapgen_constructor & m, const point_omt_ms & p, const ter_id & id ) { return m.ter_set( p, id ); } );
        luna::set_fx( ut, "has_furn_flag_at",
        []( const mapgen_constructor & m, const std::string & flag, const point_omt_ms & p ) {
            return m.has_flag_furn( flag, p );
        } );
        luna::set_fx( ut, "get_furn_at",
        []( const mapgen_constructor & m, const point_omt_ms & p ) { return m.furn( p ); } );
        luna::set_fx( ut, "set_furn_at",
        []( mapgen_constructor & m, const point_omt_ms & p, const furn_id & id ) { m.furn_set( p, id ); } );
        DOC( "Returns a furniture variable at the position, or `default` (empty string if omitted) when it is not set." );
        luna::set_fx( ut, "get_furn_var_at", []( const mapgen_constructor & m, const point_omt_ms & p,
        const std::string & key, sol::optional<std::string> default_value ) -> std::string {
            const auto *vars = m.furn_vars( p );
            return vars ? vars->get( key, default_value.value_or( "" ) ) : default_value.value_or( "" );
        } );
        DOC( "Sets a furniture variable at the position. Returns false if the position is out of bounds." );
        luna::set_fx( ut, "set_furn_var_at", []( mapgen_constructor & m, const point_omt_ms & p,
        const std::string & key, const std::string & value ) -> bool {
            auto *vars = m.furn_vars( p );
            if( !vars ) { return false; }
            vars->set( key, value );
            return true;
        } );
        DOC( "Returns whether a furniture variable is set at the position." );
        luna::set_fx( ut, "has_furn_var_at", []( const mapgen_constructor & m, const point_omt_ms & p,
        const std::string & key ) -> bool {
            const auto *vars = m.furn_vars( p );
            return vars && vars->contains( key );
        } );
        DOC( "Returns all furniture variables at the position as a table mapping each name to its value." );
        luna::set_fx( ut, "get_furn_vars_table_at", []( const mapgen_constructor & m,
                      const point_omt_ms & p,
        sol::this_state state ) { return tile_vars_table( m.furn_vars( p ), state ); } );
        DOC( "Removes a furniture variable at the position. Returns whether a variable was removed." );
        luna::set_fx( ut, "erase_furn_var_at", []( mapgen_constructor & m, const point_omt_ms & p,
        const std::string & key ) -> bool {
            auto *vars = m.furn_vars( p );
            if( !vars || !vars->contains( key ) ) { return false; }
            vars->erase( key );
            return true;
        } );

        DOC( "Returns a terrain variable at the position, or `default` (empty string if omitted) when it is not set." );
        luna::set_fx( ut, "get_ter_var_at", []( const mapgen_constructor & m, const point_omt_ms & p,
        const std::string & key, sol::optional<std::string> default_value ) -> std::string {
            const auto *vars = m.ter_vars( p );
            return vars ? vars->get( key, default_value.value_or( "" ) ) : default_value.value_or( "" );
        } );
        DOC( "Sets a terrain variable at the position. Returns false if the position is out of bounds." );
        luna::set_fx( ut, "set_ter_var_at", []( mapgen_constructor & m, const point_omt_ms & p,
        const std::string & key, const std::string & value ) -> bool {
            auto *vars = m.ter_vars( p );
            if( !vars ) { return false; }
            vars->set( key, value );
            return true;
        } );
        DOC( "Returns whether a terrain variable is set at the position." );
        luna::set_fx( ut, "has_ter_var_at", []( const mapgen_constructor & m, const point_omt_ms & p,
        const std::string & key ) -> bool {
            const auto *vars = m.ter_vars( p );
            return vars && vars->contains( key );
        } );
        DOC( "Returns all terrain variables at the position as a table mapping each name to its value." );
        luna::set_fx( ut, "get_ter_vars_table_at", []( const mapgen_constructor & m, const point_omt_ms & p,
        sol::this_state state ) { return tile_vars_table( m.ter_vars( p ), state ); } );
        DOC( "Removes a terrain variable at the position. Returns whether a variable was removed." );
        luna::set_fx( ut, "erase_ter_var_at", []( mapgen_constructor & m, const point_omt_ms & p,
        const std::string & key ) -> bool {
            auto *vars = m.ter_vars( p );
            if( !vars || !vars->contains( key ) ) { return false; }
            vars->erase( key );
            return true;
        } );
        luna::set_fx( ut, "get_temperature",
        []( const mapgen_constructor & m, const point_omt_ms & p ) { return m.get_temperature( p ); } );
        luna::set_fx( ut, "set_temperature",
        []( mapgen_constructor & m, const point_omt_ms & p, const int temp ) { m.set_temperature( p, temp ); } );
        luna::set_fx( ut, "add_field_at", []( mapgen_constructor & m, const point_omt_ms & p,
        const field_type_id & fid, int intensity, const time_duration & age ) -> bool {
            return m.add_field( p, fid, intensity, age );
        } );
        luna::set_fx( ut, "remove_field_at", &mapgen_constructor::remove_field );
        luna::set_fx( ut, "get_trap_at",
                      []( mapgen_constructor & m, const point_omt_ms & p ) -> trap_id { return m.tr_at( p ).loadid; } );
        luna::set_fx( ut, "set_trap_at", &mapgen_constructor::trap_set );
        luna::set_fx( ut, "remove_trap_at", &mapgen_constructor::remove_trap );

        luna::set_fx( ut, "is_ot_match",
                      []( std::string ref, oter_id & id, ot_match_type match ) -> bool { return is_ot_match( ref, id, match ); } );
        luna::set_fx( ut, "draw_fill_background",
        []( mapgen_constructor & m, std::string ref ) { m.draw_fill_background( ter_id( ref ) ); } );
        luna::set_fx( ut, "place_spawns", []( mapgen_constructor & m, std::string id, int chance,
        point_omt_ms topleft, point_omt_ms bottomright, float density, bool single ) {
            m.place_spawns( mongroup_id( id ), chance, topleft, bottomright, density, single );
        } );
        luna::set_fx( ut, "place_items", []( mapgen_constructor & m, std::string id, int chance,
        point_omt_ms topleft, point_omt_ms bottomright, bool onflat ) {
            m.place_items( item_group_id( id ), chance, topleft, bottomright, onflat,
                           calendar::start_of_cataclysm );
        } );
        luna::set_fx( ut, "rotate", []( mapgen_constructor & m, int turns ) { m.rotate( turns ); } );
        luna::set_fx( ut, "make_rubble", []( mapgen_constructor & m, point_omt_ms point,
        furn_id & fid, ter_id & tid ) { m.make_rubble( point, fid, tid ); } );
        luna::set_fx( ut, "destroy", []( mapgen_constructor & m, point_omt_ms point ) { m.destroy( point ); } );
    }

    // Register 'item_stack' class to be used in Lua
#define UT_CLASS item_stack
    {
        DOC( "Iterate over this using pairs() for reading. Can also be indexed." );
        sol::usertype<item_stack> ut = luna::new_usertype<item_stack>( lua, luna::no_bases,
                                       luna::no_constructor );

        luna::set_fx( ut, sol::meta_function::pairs, item_stack_lua_pairs );
        luna::set_fx( ut, sol::meta_function::length, item_stack_lua_length );
        luna::set_fx( ut, sol::meta_function::index, item_stack_lua_index );

        DOC( "Modifying the stack while iterating may cause problems. This returns a frozen copy of the items in the stack for safe modification of the stack (eg. removing items while iterating)." );
        luna::set_fx( ut, "items", []( UT_CLASS & c ) {
            std::vector<item *> ret{};
            std::ranges::copy( c, std::back_inserter( ret ) );
            return ret;
        } );
        SET_FX( remove );
        luna::set_fx( ut, "insert", []( UT_CLASS & c, detached_ptr<item> &i ) {
            c.insert( std::move( i ) );
        } );
        SET_FX( clear );
        SET_FX_N( size, "count" );
        SET_FX( amount_can_fit );
        SET_FX( count_limit );
        SET_FX( free_volume );
        SET_FX( stored_volume );
        SET_FX( max_volume );
        SET_FX( move_all_to );
        SET_FX( only_item );
        SET_FX_T( stacks_with, item * ( const item & ) );
    }
#undef UT_CLASS

    // Register 'map_stack' class to be used in Lua
    {
        sol::usertype<map_stack> ut = luna::new_usertype<map_stack>( lua, luna::bases<item_stack>(),
                                      luna::no_constructor );

        luna::set_fx( ut, "as_item_stack", []( map_stack & ref ) -> item_stack& { return ref; } );

        luna::set_fx( ut, sol::meta_function::pairs, item_stack_lua_pairs );
        luna::set_fx( ut, sol::meta_function::length, item_stack_lua_length );
        luna::set_fx( ut, sol::meta_function::index, item_stack_lua_index );
    }
}

void cata::detail::reg_distribution_grid( sol::state &lua )
{
    {
        DOC( "Power generation and consumption statistics for a grid" );
        sol::usertype<power_stat> ut =
            luna::new_usertype<power_stat>(
                lua,
                luna::no_bases,
                luna::no_constructor
            );

        DOC( "Power generation in watts" );
        luna::set( ut, "gen_w", &power_stat::gen_w );
        DOC( "Power consumption in watts" );
        luna::set( ut, "use_w", &power_stat::use_w );
        DOC( "Net power (generation - consumption) in watts" );
        luna::set_fx( ut, "net_w", &power_stat::net_w );

        luna::set_fx( ut, sol::meta_function::addition, &power_stat::operator+ );
    }

    {
        DOC( "A grid that organizes producers, storage and consumers of a resource like electricity" );
        sol::usertype<distribution_grid> ut =
            luna::new_usertype<distribution_grid>(
                lua,
                luna::no_bases,
                luna::no_constructor
            );

        DOC( "Check if grid is empty" );
        luna::set_fx( ut, "empty", &distribution_grid::empty );
        DOC( "Check if grid is valid" );
        luna::set_fx( ut, "is_valid",
                      []( const distribution_grid & g ) -> bool { return static_cast<bool>( g ); } );
        DOC( "Update the grid to the given time point" );
        luna::set_fx( ut, "update", &distribution_grid::update );
        DOC( "Modify resource amount. First argument is amount, second (optional) controls recursive behavior (default true)" );
        luna::set_fx( ut, "get_resource",
        []( const distribution_grid & g, sol::optional<bool> recurse ) { return g.get_resource( recurse.value_or( true ) ); } );
        luna::set_fx( ut, "mod_resource",
        []( distribution_grid & g, int amt, sol::optional<bool> recurse ) { return g.mod_resource( amt, recurse.value_or( true ) ); } );
        DOC( "Get current resource amount. Boolean argument (optional) controls recursive behavior (default true)" );
        DOC( "Get vector of absolute map square coordinates of grid contents" );
        luna::set_fx( ut, "get_contents", &distribution_grid::get_contents );
        DOC( "Get power generation and consumption statistics for the grid" );
        luna::set_fx( ut, "get_power_stat", &distribution_grid::get_power_stat );
    }

    {
        DOC( "Manages all active distribution grids" );
        sol::usertype<distribution_grid_tracker> ut =
            luna::new_usertype<distribution_grid_tracker>(
                lua,
                luna::no_bases,
                luna::no_constructor
            );

        DOC( "Get grid at absolute map square position" );
        luna::set_fx( ut, "grid_at",
                      sol::overload(
                          []( distribution_grid_tracker & tr, const tripoint_abs_ms & p ) -> distribution_grid& { return tr.grid_at( p ); }, // *NOPAD*
                          []( const distribution_grid_tracker & tr, const tripoint_abs_ms & p ) -> const distribution_grid& { return tr.grid_at( p ); } // *NOPAD*
                      ) );
        DOC( "Get unique identifier for grid at given overmap tile (for debug purposes, returns 0 if no grid)" );
        luna::set_fx( ut, "debug_grid_id",
                      []( const distribution_grid_tracker & tr, const tripoint_abs_omt & omt_pos ) -> std::uintptr_t { return tr.debug_grid_id( omt_pos ); } );
        DOC( "Update all grids to the given time point" );
        luna::set_fx( ut, "update", &distribution_grid_tracker::update );
        DOC( "Notify tracker that a tile at the given position has changed" );
        luna::set_fx( ut, "on_changed",
        []( distribution_grid_tracker & tr, const tripoint_abs_ms & p ) {
            tr.on_changed( p );
        } );
        DOC( "Notify tracker that game options have changed" );
        luna::set_fx( ut, "on_options_changed", &distribution_grid_tracker::on_options_changed );
    }

}
