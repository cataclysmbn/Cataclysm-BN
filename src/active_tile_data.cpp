#include "active_tile_data.h"

#include "active_tile_data_def.h"
#include "calendar.h"
#include "debug.h"
#include "distribution_grid.h"
#include "flag.h"
#include "item.h"
#include "item/item_charge.h"
#include "itype.h"
#include "json.h"
#include "map/map.h"
#include "map/mapbuffer.h"
#include "map/submap_load_manager.h"
#include "map/wind_tile.h"
#include "rng.h"
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_part.h"
#include "vehicle/vpart_range.h"
#include "weather/weather.h"

// TODO: Shouldn't use
#include "map/submap.h"

static const itype_id itype_battery( "battery" );

namespace active_tiles
{

template<typename T>
T *furn_at( const tripoint_abs_ms &p )
{
    tripoint_abs_sm p_abs_sm;
    point_sm_ms p_within_sm;
    std::tie( p_abs_sm, p_within_sm ) = project_remain<coords::sm>( p );

    submap *sm = MAPBUFFER_REGISTRY.get( get_map().get_bound_dimension() ).load_submap_from_storage(
                     p_abs_sm );
    if( sm == nullptr ) {
        return nullptr;
    }
    auto iter = sm->active_furniture.find( p_within_sm );
    if( iter == sm->active_furniture.end() ) {
        return nullptr;
    }

    return dynamic_cast<T *>( &*iter->second );
}

template active_tile_data *furn_at<active_tile_data>( const tripoint_abs_ms & );
template vehicle_connector_tile *furn_at<vehicle_connector_tile>( const tripoint_abs_ms & );
template battery_tile *furn_at<battery_tile>( const tripoint_abs_ms & );
template steady_consumer_tile *furn_at<steady_consumer_tile>( const tripoint_abs_ms & );
template charge_watcher_tile *furn_at<charge_watcher_tile>( const tripoint_abs_ms & );
template countdown_tile *furn_at<countdown_tile>( const tripoint_abs_ms & );
template charger_tile *furn_at<charger_tile>( const tripoint_abs_ms & );
template solar_tile *furn_at<solar_tile>( const tripoint_abs_ms & );
template wind_tile *furn_at<wind_tile>( const tripoint_abs_ms & );
template grid_link_tile *furn_at<grid_link_tile>( const tripoint_abs_ms & );
template portal_tile *furn_at<portal_tile>( const tripoint_abs_ms & );

template<typename T>
T *furn_at( const tripoint_abs_ms &p, mapbuffer &buffer )
{
    tripoint_abs_sm p_abs_sm;
    point_sm_ms p_within_sm;
    std::tie( p_abs_sm, p_within_sm ) = project_remain<coords::sm>( p );

    submap *sm = buffer.load_submap_from_storage( p_abs_sm );
    if( sm == nullptr ) {
        return nullptr;
    }
    auto iter = sm->active_furniture.find( p_within_sm );
    if( iter == sm->active_furniture.end() ) {
        return nullptr;
    }

    return dynamic_cast<T *>( &*iter->second );
}

template active_tile_data *furn_at<active_tile_data>( const tripoint_abs_ms &, mapbuffer & );
template vehicle_connector_tile *furn_at<vehicle_connector_tile>( const tripoint_abs_ms &,
        mapbuffer & );
template battery_tile *furn_at<battery_tile>( const tripoint_abs_ms &, mapbuffer & );
template steady_consumer_tile *furn_at<steady_consumer_tile>( const tripoint_abs_ms &,
        mapbuffer & );
template charge_watcher_tile *furn_at<charge_watcher_tile>( const tripoint_abs_ms &, mapbuffer & );
template countdown_tile *furn_at<countdown_tile>( const tripoint_abs_ms &, mapbuffer & );
template charger_tile *furn_at<charger_tile>( const tripoint_abs_ms &, mapbuffer & );
template solar_tile *furn_at<solar_tile>( const tripoint_abs_ms &, mapbuffer & );
template wind_tile *furn_at<wind_tile>( const tripoint_abs_ms &, mapbuffer & );
template grid_link_tile *furn_at<grid_link_tile>( const tripoint_abs_ms &, mapbuffer & );
template portal_tile *furn_at<portal_tile>( const tripoint_abs_ms &, mapbuffer & );

void furn_transform::serialize( JsonOut &jsout ) const
{
    jsout.start_object();
    jsout.member( "id", id );
    jsout.member( "msg", msg );
    jsout.end_object();
}

void furn_transform::deserialize( JsonIn &jsin )
{
    JsonObject jo = jsin.get_object();

    jo.read( "id", id );
    jo.read( "msg", msg );
}

} // namespace active_tiles

active_tile_data::~active_tile_data() = default;

void active_tile_data::serialize( JsonOut &jsout ) const
{
    jsout.member( "last_updated", last_updated );
    store( jsout );
}

void active_tile_data::deserialize( JsonIn &jsin )
{
    JsonObject jo( jsin );
    jo.read( "last_updated", last_updated );
    load( jo );
}

class null_tile_data : public active_tile_data
{
        void update_internal( time_point, const tripoint_abs_ms &, distribution_grid & ) override
        {}
        active_tile_data *clone() const override {
            return new null_tile_data( *this );
        }

        const std::string &get_type() const override {
            static const std::string type( "null" );
            return type;
        }
        void store( JsonOut & ) const override
        {}
        void load( JsonObject & ) override
        {}
};

namespace
{

auto compute_solar_energy( int power, float sunlight_input ) -> float
{
    return power * ( sunlight_input / default_daylight_level() );
};

} // namespace

void solar_tile::update_internal( time_point to, const tripoint_abs_ms &p, distribution_grid &grid )
{
    constexpr time_point zero = time_point::from_turn( 0 );
    constexpr time_duration tick_length = 10_minutes;
    constexpr int tick_turns = to_turns<int>( tick_length );
    time_duration till_then = get_last_updated() - zero;
    time_duration till_now = to - zero;
    // This is just for rounding to nearest tick
    time_duration ticks_then = till_then / tick_turns;
    time_duration ticks_now = till_now / tick_turns;
    // This is to cut down on sum_conditions
    if( ticks_then == ticks_now ) {
        return;
    }
    time_duration rounded_then = ticks_then * tick_turns;
    time_duration rounded_now = ticks_now * tick_turns;

    // TODO: Use something that doesn't calc a ton of worthless crap
    const auto total_sunlight = sum_conditions( zero + rounded_then, zero + rounded_now,
                                p ).sunlight;

    const auto raw_produced = compute_solar_energy( power, total_sunlight );
    const auto produced = static_cast<int64_t>( raw_produced ) / 1000;

    grid.mod_resource( static_cast<int>( std::min( static_cast<int64_t>( INT_MAX ), produced ) ) );
}

auto solar_tile::get_power_w() const -> int
{
    return static_cast<int>( compute_solar_energy( power, sunlight( calendar::turn ) ) );
}


active_tile_data *solar_tile::clone() const
{
    return new solar_tile( *this );
}

const std::string &solar_tile::get_type() const
{
    static const std::string type( "solar" );
    return type;
}

void solar_tile::store( JsonOut &jsout ) const
{
    jsout.member( "power", power );
}

void solar_tile::load( JsonObject &jo )
{
    // Can't use generic_factory because we don't have unique ids
    jo.read( "power", power );
    // TODO: Remove all of this, it's a hack around a mistake
    int dummy;
    jo.read( "stored_energy", dummy, false );
    jo.read( "max_energy", dummy, false );

}

void battery_tile::update_internal( time_point, const tripoint_abs_ms &, distribution_grid & )
{
    // TODO: Shouldn't have this function!
}

active_tile_data *battery_tile::clone() const
{
    return new battery_tile( *this );
}

const std::string &battery_tile::get_type() const
{
    static const std::string type( "battery" );
    return type;
}

void battery_tile::store( JsonOut &jsout ) const
{
    jsout.member( "stored", stored );
    jsout.member( "max_stored", max_stored );
}
void battery_tile::load( JsonObject &jo )
{
    jo.read( "stored", stored );
    jo.read( "max_stored", max_stored );
}

int battery_tile::get_resource() const
{
    return stored;
}

int battery_tile::mod_resource( int amt )
{
    // TODO: Avoid int64 math if possible
    std::int64_t sum = static_cast<std::int64_t>( stored ) + amt;
    if( sum >= max_stored ) {
        stored = max_stored;
        return sum - max_stored;
    } else if( sum <= 0 ) {
        stored = 0;
        return sum - stored;
    } else {
        stored = sum;
        return 0;
    }
}

void charge_watcher_tile::update_internal( time_point /*to*/, const tripoint_abs_ms &p,
        distribution_grid &grid )
{
    int amt_stored = grid.get_resource();

    if( amt_stored >= min_power ) {
        get_distribution_grid_tracker().get_transform_queue().add( p, transform.id, transform.msg );
    }
}

active_tile_data *charge_watcher_tile::clone() const
{
    return new charge_watcher_tile( *this );
}

const std::string &charge_watcher_tile::get_type() const
{
    static const std::string type( "charge_watcher" );
    return type;
}

void charge_watcher_tile::store( JsonOut &jsout ) const
{
    jsout.member( "min_power", min_power );
    jsout.member( "transform", transform );
}

void charge_watcher_tile::load( JsonObject &jo )
{
    jo.read( "min_power", min_power );
    jo.read( "transform", transform );
}

namespace
{
auto can_recharge( const item &n ) -> bool { return n.has_flag( flag_RECHARGE ) || n.has_flag( flag_USE_UPS ); }
auto needs_charge( const item &n ) -> bool
{
    return n.ammo_capacity() > n.ammo_remaining() ||
           ( n.type->battery && n.type->battery->max_capacity > n.energy_remaining() );
}
} // namespace

auto charger_tile::is_charging( const tripoint_abs_ms &p, mapbuffer &mb ) const -> bool
{
    const auto split = project_remain<coords::sm>( p );
    const auto *sm = mb.load_submap_from_storage( split.quotient_tripoint );
    if( sm == nullptr ) {
        return false;
    }
    return std::ranges::any_of( sm->get_items( split.remainder ), []( const auto & outer ) {
        auto found = false;
        outer->visit_items( [&found]( const item * it ) {
            if( !can_recharge( *it ) ) {
                return VisitResponse::NEXT;
            }
            found = needs_charge( *it );
            return found ? VisitResponse::ABORT : VisitResponse::SKIP;
        } );
        return found;
    } );
}

void charger_tile::update_internal( time_point to, const tripoint_abs_ms &p,
                                    distribution_grid &grid )
{
    tripoint_abs_sm p_abs_sm;
    point_sm_ms p_within_sm;
    std::tie( p_abs_sm, p_within_sm ) = project_remain<coords::sm>( p );

    submap *sm = MAPBUFFER_REGISTRY.get( get_map().get_bound_dimension() ).load_submap_from_storage(
                     p_abs_sm );
    if( sm == nullptr ) {
        return;
    }
    std::int64_t power = this->power * to_seconds<std::int64_t>( to - get_last_updated() );
    // TODO: Make not a copy from map.cpp
    for( item *const outer : sm->get_items( p_within_sm ) ) {
        outer->visit_items( [&power, &grid]( item * it ) {
            item &n = *it;
            if( !can_recharge( n ) ) {
                return VisitResponse::NEXT;
            }
            if( needs_charge( n ) ) {
                while( power >= 1000 || x_in_y( power, 1000 ) ) {
                    const int missing = grid.mod_resource( -1 );
                    if( missing == 0 ) {
                        if( n.is_battery() ) {
                            n.mod_energy( 1_kJ );
                        } else {
                            add_charges( n, { .qty = 1, .fallback = itype_battery } );
                        }
                    }
                    power -= 1000;
                }
                return VisitResponse::ABORT;
            }

            return VisitResponse::SKIP;
        } );
    }
}

active_tile_data *charger_tile::clone() const
{
    return new charger_tile( *this );
}

const std::string &charger_tile::get_type() const
{
    static const std::string type( "charger" );
    return type;
}

void charger_tile::store( JsonOut &jsout ) const
{
    jsout.member( "power", power );
}

void charger_tile::load( JsonObject &jo )
{
    jo.read( "power", power );
}

void steady_consumer_tile::update_internal( time_point to, const tripoint_abs_ms &p,
        distribution_grid &grid )
{
    int ticks = calendar::ticks_between( get_last_updated(), to, consume_every );
    if( ticks == 0 ) {
        return;
    }

    std::int64_t power = this->power * ticks;
    int missing = grid.mod_resource( -power );

    if( missing == 0 ) {
        return;
    }

    if( transform.id.is_null() ) {
        return;
    }

    get_distribution_grid_tracker().get_transform_queue().add( p, transform.id, transform.msg );
}

active_tile_data *steady_consumer_tile::clone() const
{
    return new steady_consumer_tile( *this );
}

const std::string &steady_consumer_tile::get_type() const
{
    static const std::string type( "steady_consumer" );
    return type;
}

void steady_consumer_tile::store( JsonOut &jsout ) const
{
    jsout.member( "power", power );
    jsout.member( "consume_every", consume_every );
    jsout.member( "transform", transform );
}

void steady_consumer_tile::load( JsonObject &jo )
{
    jo.read( "power", power );
    jo.read( "consume_every", consume_every );
    jo.read( "transform", transform );
}

void vehicle_connector_tile::update_internal( time_point, const tripoint_abs_ms &,
        distribution_grid & )
{
}

active_tile_data *vehicle_connector_tile::clone() const
{
    return new vehicle_connector_tile( *this );
}

const std::string &vehicle_connector_tile::get_type() const
{
    static const std::string type( "vehicle_connector" );
    return type;
}

void vehicle_connector_tile::store( JsonOut &jsout ) const
{
    jsout.member( "connected_vehicles", connected_vehicles );
}

void vehicle_connector_tile::load( JsonObject &jo )
{
    jo.read( "connected_vehicles", connected_vehicles );
}

void countdown_tile::update_internal( time_point to, const tripoint_abs_ms &p,
                                      distribution_grid & )
{
    if( ticks == -1 ) {
        ticks = to_turns<int>( timer );
    }
    ticks = ticks - ( to_turns<int>( to - calendar::turn_zero ) - to_turns<int>
                      ( get_last_updated() - calendar::turn_zero ) );
    if( ticks > 0 ) {
        return;
    }

    get_distribution_grid_tracker().get_transform_queue().add( p, transform.id, transform.msg );

}

active_tile_data *countdown_tile::clone() const
{
    return new countdown_tile( *this );
}

const std::string &countdown_tile::get_type() const
{
    static const std::string type( "countdown" );
    return type;
}

void countdown_tile::store( JsonOut &jsout ) const
{
    jsout.member( "timer", timer );
    jsout.member( "transform", transform );
    jsout.member( "ticks", ticks );
}

void countdown_tile::load( JsonObject &jo )
{
    jo.read( "timer", timer );
    jo.read( "transform", transform );
    jo.read( "ticks", ticks );
}

void grid_link_tile::update_internal( time_point, const tripoint_abs_ms &,
                                      distribution_grid & )
{
    // Power equalisation and upkeep are handled by game::tick_portal_links()
    // outside the normal per-grid update path.  Nothing to do here.
}

active_tile_data *grid_link_tile::clone() const
{
    return new grid_link_tile( *this );
}

const std::string &grid_link_tile::get_type() const
{
    static const std::string type( "grid_link" );
    return type;
}

void grid_link_tile::store( JsonOut &jsout ) const
{
    jsout.member( "linked", linked );
    jsout.member( "paused", paused );
    if( linked ) {
        jsout.member( "target_dim_id", target_dim_id.str() );
        jsout.member( "target_pos", target_pos.raw() );
    }
}

void grid_link_tile::load( JsonObject &jo )
{
    jo.read( "linked", linked );
    jo.read( "paused", paused );
    if( linked ) {
        auto raw_target_dim_id = std::string{};
        jo.read( "target_dim_id", raw_target_dim_id );
        target_dim_id = dimension_id( raw_target_dim_id );
        tripoint raw;
        jo.read( "target_pos", raw );
        target_pos = tripoint_abs_ms( raw );
    }
}

// ---- portal_tile -----------------------------------------------------------

void portal_tile::update_internal( time_point, const tripoint_abs_ms &p, distribution_grid & )
{
    if( !linked || load_radius <= 0 ) {
        return;
    }
    // Keep target area resident each tick if a load_radius is configured.
    const auto center_sm = project_to<coords::sm>( target_pos.xy() );
    const auto begin = center_sm - point_rel_sm( load_radius, load_radius );
    const auto end = center_sm + point_rel_sm( load_radius + 1, load_radius + 1 );
    if( preload_handle_ == 0 ) {
        preload_handle_ = submap_loader.request_load(
                              load_request_source::portal_preload,
                              target_dim_id, begin, end );
    } else {
        submap_loader.update_request( preload_handle_, begin, end );
    }
    ( void )p;
}

active_tile_data *portal_tile::clone() const
{
    auto *copy = new portal_tile( *this );
    // Don't copy the handle — the clone gets its own.
    copy->preload_handle_ = 0;
    return copy;
}

const std::string &portal_tile::get_type() const
{
    static const std::string type( "portal" );
    return type;
}

void portal_tile::store( JsonOut &jsout ) const
{
    jsout.member( "linked", linked );
    jsout.member( "allow_bionic_tap", allow_bionic_tap );
    jsout.member( "one_way", one_way );
    jsout.member( "load_radius", load_radius );
    if( !linkable_item_flag.empty() ) {
        jsout.member( "linkable_item_flag", linkable_item_flag );
    }
    if( !dynamic_special.is_null() ) {
        jsout.member( "dynamic_special", dynamic_special );
    }
    if( linked ) {
        jsout.member( "target_dim_id", target_dim_id.str() );
        jsout.member( "target_pos", target_pos.raw() );
    }
}

void portal_tile::load( JsonObject &jo )
{
    jo.read( "linked", linked );
    jo.read( "allow_bionic_tap", allow_bionic_tap );
    jo.read( "one_way", one_way );
    jo.read( "load_radius", load_radius );
    jo.read( "linkable_item_flag", linkable_item_flag );
    if( jo.has_member( "dynamic_special" ) ) {
        jo.read( "dynamic_special", dynamic_special );
    }
    if( linked ) {
        auto raw_target_dim_id = std::string{};
        jo.read( "target_dim_id", raw_target_dim_id );
        target_dim_id = dimension_id( raw_target_dim_id );
        tripoint raw;
        jo.read( "target_pos", raw );
        target_pos = tripoint_abs_ms( raw );
    }
}

// ----------------------------------------------------------------------------

static std::map<std::string, std::unique_ptr<active_tile_data>> build_type_map()
{
    std::map<std::string, std::unique_ptr<active_tile_data>> type_map;
    const auto add_type = [&type_map]( active_tile_data * arg ) {
        type_map[arg->get_type()].reset( arg );
    };
    add_type( new battery_tile() );
    add_type( new charge_watcher_tile() );
    add_type( new charger_tile() );
    add_type( new solar_tile() );
    add_type( new wind_tile() );
    add_type( new steady_consumer_tile() );
    add_type( new vehicle_connector_tile() );
    add_type( new countdown_tile() );
    add_type( new grid_link_tile() );
    add_type( new portal_tile() );
    return type_map;
}

active_tile_data *active_tile_data::create( const std::string &id )
{
    static const auto type_map = build_type_map();
    const auto iter = type_map.find( id );
    if( iter == type_map.end() ) {
        debugmsg( "Invalid active_tile_data id %s", id.c_str() );
        return new null_tile_data();
    }

    active_tile_data *new_tile = iter->second->clone();
    new_tile->last_updated = calendar::start_of_cataclysm;
    return new_tile;
}
