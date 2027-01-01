#include "pathfinding.h"

#include "coordinates.h"
#include "game.h"
#include "game_constants.h"
#include "map/map.h"
#include "map/mapbuffer.h"
#include "map/mapbuffer_registry.h"
#include "map/submap.h"
#include "map_iterator.h"
#include "math/point.h"
#include "trap.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_part.h"
#include "vehicle/vpart_position.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <queue>
#include <ranges>
#include <vector>

static constexpr std::array<point_rel_ms, 8> DIRS_2D = {
    point_rel_ms::north_east(),
    point_rel_ms::north_west(),
    point_rel_ms::south_west(),
    point_rel_ms::south_east(),
    point_rel_ms::east(),
    point_rel_ms::north(),
    point_rel_ms::west(),
    point_rel_ms::south(),
};

decltype( Pathfinding::d_maps_store ) Pathfinding::d_maps_store = {};
decltype( Pathfinding::d_maps ) Pathfinding::d_maps = {};
decltype( Pathfinding::z_area ) Pathfinding::z_area = {};
decltype( Pathfinding::z_caches_dirty ) Pathfinding::z_caches_dirty = true;
decltype( Pathfinding::z_caches_include_open_air ) Pathfinding::z_caches_include_open_air = false;
decltype( Pathfinding::z_caches ) Pathfinding::z_caches = {};
decltype( Pathfinding::z_caches_open_air ) Pathfinding::z_caches_open_air = {};
decltype( Pathfinding::cached_closest_z_changes ) Pathfinding::cached_closest_z_changes = {};

// Thanks for nothing, MVSC
// For our MVSC builds, std::is_nan and std::is_inf are not constexpr
//   so we have to make our own
static constexpr bool is_nan( float x )
{
#if defined(_MSC_VER)
    return x != x;
#else
    return std::isnan( x );
#endif
}
static constexpr bool is_inf( float x )
{
#if defined(_MSC_VER)
    return x == INFINITY || x == -INFINITY;
#else
    return std::isinf( x );
#endif
}

namespace
{

auto cached_ramp_vehicle = static_cast<const vehicle *>( nullptr );
auto cached_ramp_deck = 0;

struct pathfinding_tile {
    ter_id terrain;
    furn_id furniture;
    trap_id trap;
    optional_vpart_position vehicle_part;
    int move_cost = 0;

    auto vehicle_ptr() const -> vehicle * { // *NOPAD*
        if( !vehicle_part ) {
            return nullptr;
        }
        return &vehicle_part->vehicle();
    }

    auto part_index() const -> int {
        if( !vehicle_part ) {
            return -1;
        }
        return static_cast<int>( vehicle_part->part_index() );
    }
};

auto pathfinding_lookup_options() -> mapbuffer_lookup_options
{
    return { .mode = mapbuffer_lookup_mode::simulated_only };
}

auto get_pathfinding_tile( const mapbuffer_abs_tile_reader &reader, const tripoint_abs_ms &pos )
-> std::optional<pathfinding_tile>
{
    const auto tile = reader.get_tile_with_vehicle( pos );
    if( !tile ) {
        return std::nullopt;
    }
    const auto &tile_view = tile->tile();

    return pathfinding_tile {
        .terrain = tile_view.get_ter(),
        .furniture = tile_view.get_furn(),
        .trap = tile_view.get_trap(),
        .vehicle_part = tile->vehicle_part(),
        .move_cost = tile->move_cost(),
    };
}

auto passable_ter_furn_at( const mapbuffer_abs_tile_reader &reader,
                           const tripoint_abs_ms &pos ) -> bool
{
    const auto tile = reader.get_tile( pos );
    if( !tile ) {
        return false;
    }

    return tile->passable_ter_furn();
}

} // namespace

// PathfindingSettings impls
int PathfindingSettings::z_move_type() const
{
    int result = 0;
    result += this->can_fly ? 1 << 0 : 0;
    result += this->can_climb_stairs ? 1 << 1 : 0;
    return result;
}
// RouteSettings impls
constexpr bool RouteSettings::is_relative_search_domain() const
{
    return !( this->search_cone_angle >= 180. ||
              is_inf( this->search_radius_coeff ) );
}
constexpr bool RouteSettings::is_in_search_cone( const point_abs_ms start,
        const point_abs_ms pos,
        const point_abs_ms end ) const
{
    assert( 0.0 <= this->search_cone_angle );

    if( this->search_cone_angle >= 180. ) {
        return true;
    }

    // A couple special cases for boundaries
    if( start == pos || start == end ) {
        return true;
    }

    const units::angle max_cone_angle =
        units::from_degrees( this->search_cone_angle );

    const auto objective_delta = end - start;
    const units::angle objective_angle =
        units::atan2( objective_delta.y(), objective_delta.x() );

    const auto conic_delta = pos - start;
    const units::angle conic_angle = units::atan2( conic_delta.y(), conic_delta.x() );

    const units::angle deviation = conic_angle - objective_angle;

    return -max_cone_angle <= deviation && deviation <= max_cone_angle;
}
constexpr bool RouteSettings::is_in_search_radius( const point_abs_ms start,
        const point_abs_ms pos,
        const point_abs_ms end ) const
{
    if( is_inf( search_radius_coeff ) ) {
        return true;
    }

    const auto midpoint = point_abs_ms( ( end.raw() + start.raw() ) / 2 );

    const float objective_distance =
        rl_dist_exact( tripoint_abs_ms( start, 0 ), tripoint_abs_ms( end, 0 ) );
    const float search_radius =
        ( objective_distance * this->search_radius_coeff ) / 2;
    const float distance_to_objective =
        rl_dist_exact( tripoint_abs_ms( pos, 0 ), tripoint_abs_ms( midpoint, 0 ) );

    return distance_to_objective <= search_radius;
}
unsigned int RouteSettings::rank_weighted_rng( const unsigned int n ) const
{
    assert( -1. <= this->alpha && this->alpha <= 1. );

    // Trivial cases
    if( this->alpha >= 1. ) {
        return 0;
    }

    if( this->alpha <= -1. ) {
        return n - 1;
    }

    if( this->alpha == 0. ) {
        return rng( 0, n - 1 );
    }

    const float r = rng_float( 0.0, 1.0 );
    const float exp = ( 1. + this->alpha ) / ( 1. - this->alpha );
    const unsigned int selected_n = static_cast<unsigned int>( n * powf( r, exp ) );
    // DO NOT remove the modulo.
    // `selected_n` may sometimes be == n due to floating point_bub_ms stuff rounding
    // rarely causing r^exp being >= 1 if alpha is low enough
    return selected_n % n;
}
/// Pathfinding: verifications
bool Pathfinding::in_bounds( const point_abs_ms &p )
{
    // Specialized for pathfinding
    const auto offset = this->map_pos_offset( p );
    if( offset.x() < -1 || offset.x() > this->map_x_ || offset.y() < -1 ||
        offset.y() > this->map_y_ ) {
        return false;
    }
    return this->tile_state_at( p ) != State::BOUNDS;
}
bool Pathfinding::is_in_limited_domain(
    const point_abs_ms &start, const point_abs_ms &p, const RouteSettings &route_settings )
{
    // Could be NaN if max_f_coeff = INFINITY * 0
    const float max_f = route_settings.max_f_coeff * (
                            route_settings.f_limit_based_on_max_dist ?
                            route_settings.max_dist :
                            rl_dist_exact( tripoint_abs_ms( start, this->z ), tripoint_abs_ms( this->dest, this->z ) )
                        );

    const bool is_in_f_limited_area = is_nan( max_f ) || this->get_f_unbiased( p ) <= max_f;
    const bool is_in_search_radius = route_settings.is_in_search_radius( start, p, this->dest );
    const bool is_in_search_cone = route_settings.is_in_search_cone( start, p, this->dest );

    return is_in_f_limited_area && is_in_search_radius && is_in_search_cone;
}

/// Pathfinding: constructor
Pathfinding::Pathfinding( int mx, int my )
    : map_x_( mx ), map_y_( my )
    , p_map( mx * my, 0.0f )
    , g_map( mx * my, 0.0f )
    , tile_state( ( mx + 2 ) * ( my + 2 ), State::UNVISITED )
{}

/// Pathfinding: map indexing
point_rel_ms Pathfinding::map_pos_offset( const point_abs_ms &p ) const
{
    return p - this->origin;
}

float &Pathfinding::p_at( const point_abs_ms &p )
{
    const auto offset = this->map_pos_offset( p );
    return this->p_map[offset.y() * this->map_x_ + offset.x()];
};
float &Pathfinding::g_at( const point_abs_ms &p )
{
    const auto offset = this->map_pos_offset( p );
    return this->g_map[offset.y() * this->map_x_ + offset.x()];
};
float Pathfinding::get_f_unbiased( const point_abs_ms &p )
{
    return this->p_at( p ) + this->g_at( p );
}
float Pathfinding::get_f_biased( const point_abs_ms &p, const point_abs_ms &start,
                                 float h_coeff )
{
    return this->get_f_unbiased( p ) + ( h_coeff * rl_dist_exact(
            tripoint_abs_ms( p, 0 ), tripoint_abs_ms( start, 0 ) ) );
}
Pathfinding::State &Pathfinding::tile_state_at( const point_abs_ms &p )
{
    const auto offset = this->map_pos_offset( p );
    return this->tile_state[( offset.y() + 1 ) * ( this->map_x_ + 2 ) + ( offset.x() + 1 )];
}
/// Pathfinding: d-map wide changes
void Pathfinding::produce_d_map( point_abs_ms dest, int z, PathfindingSettings settings )
{
    if( Pathfinding::d_maps_store.empty() ) {
        std::unique_ptr<Pathfinding> d_map = std::make_unique<Pathfinding>( g_mapsize_x, g_mapsize_y );
        Pathfinding::d_maps_store.push_back( std::move( d_map ) );
    }

    std::unique_ptr<Pathfinding> d_map = std::move( Pathfinding::d_maps_store.back() );
    Pathfinding::d_maps_store.pop_back();

    d_map->dest = dest;
    d_map->z = z;
    d_map->origin = project_to<coords::ms>( get_map().get_abs_sub() );
    d_map->settings = settings;

    Pathfinding::d_maps.push_back( std::move( d_map ) );
}
void Pathfinding::clear_d_maps()
{
    for( auto &map : Pathfinding::d_maps ) {
        map->reset_maps();
        map->reset_tile_state();
        map->unbiased_frontier.clear();
        map->forbidden_moves.clear();
        map->domain = Pathfinding::MapDomain::RELATIVE_DOMAIN;
        map->is_explored = false;
        Pathfinding::d_maps_store.push_back( std::move( map ) );
    }
    Pathfinding::d_maps.clear();
    Pathfinding::cached_closest_z_changes.clear();
}
void Pathfinding::clear_pool()
{
    clear_d_maps();
    Pathfinding::d_maps_store.clear();
}
void Pathfinding::mark_dirty_z_cache()
{
    Pathfinding::z_caches_dirty = true;
    Pathfinding::z_caches_include_open_air = false;
    Pathfinding::cached_closest_z_changes.clear();
}
void Pathfinding::reset_maps()
{
    this->p_at( this->dest ) = 0.0;
    this->g_at( this->dest ) = 0.0;

    for( const point_abs_ms &p : this->map_modify_set ) {
        this->p_at( p ) = 0.0;
        this->g_at( p ) = 0.0;
    }
    this->map_modify_set.clear();
}
void Pathfinding::reset_tile_state()
{
    this->tile_state_at( this->dest ) = State::UNVISITED;

    for( const point_abs_ms &p : this->tile_state_modify_set ) {
        this->tile_state_at( p ) = State::UNVISITED;
    }

    this->tile_state_modify_set.clear();

    const int stride = this->map_x_ + 2;
    for( int y = 0; y < this->map_y_ + 2; y++ ) {
        this->tile_state[y * stride + 0] = State::BOUNDS;
        this->tile_state[y * stride + ( this->map_x_ + 1 )] = State::BOUNDS;
    }
    for( int x = 0; x < this->map_x_ + 2; x++ ) {
        this->tile_state[0 * stride + x] = State::BOUNDS;
        this->tile_state[( this->map_y_ + 1 ) * stride + x] = State::BOUNDS;
    }
}
/// Pathfinding: Z-levels
std::unordered_map<point_abs_ms, Pathfinding::ZLevelChangeOpenAirPair>
&Pathfinding::get_z_cache_open_air( const int z )
{
    assert( -OVERMAP_DEPTH <= z && z <= OVERMAP_HEIGHT );

    return Pathfinding::z_caches_open_air[z + OVERMAP_DEPTH];
}

std::vector<Pathfinding::ZLevelChange> &Pathfinding::get_z_cache( const int z )
{
    assert( -OVERMAP_DEPTH <= z && z <= OVERMAP_HEIGHT );

    return Pathfinding::z_caches[z + OVERMAP_DEPTH];
}

void Pathfinding::update_z_caches( bool update_open_air,
                                   const optional_vpart_position &ramp_source )
{
    auto &here = get_map();
    auto &buffer = MAPBUFFER_REGISTRY.get( here.get_bound_dimension() );
    const auto &dirty = here.dirty_z_submaps();
    auto cur_z_area = project_to<coords::ms>( here.get_abs_sub() );
    const auto *ramp_vehicle = ramp_source ? &ramp_source->vehicle() : nullptr;
    const auto ramp_deck = ramp_source ? ramp_source->mount().z() : 0;

    const auto reuse = !z_caches_dirty && cur_z_area == z_area &&
                       cached_ramp_vehicle == ramp_vehicle && cached_ramp_deck == ramp_deck &&
                       ( !update_open_air || z_caches_include_open_air );
    if( reuse && dirty.none() ) {
        return;
    }

    auto partial = reuse && !dirty.all() && update_open_air == z_caches_include_open_air;
    const auto changed = [&]( const point_bub_sm & sm ) { return dirty[sm.x() * here.getmapsize() + sm.y()]; };
    if( partial ) {
        for( auto &target : z_caches ) {
            std::erase_if( target, [&]( const auto & edge ) {
                const auto from = project_to<coords::sm>( edge.from.xy() );
                const auto sm = abs_to_map_local( here, from );
                if( !here.inbounds( sm ) || !changed( sm ) ) {
                    return false;
                }
                // Terrain stairs generate both directions, possibly from another submap.
                if( edge.from.xy() != edge.to.xy() && from != project_to<coords::sm>( edge.to.xy() ) ) {
                    partial = false;
                }
                return true;
            } );
            if( !partial ) {
                break;
            }
        }
    }
    if( !partial ) {
        for( auto &target : z_caches ) {
            target.clear();
        }
        for( auto &target : Pathfinding::z_caches_open_air ) {
            target.clear();
        }
    }
    Pathfinding::cached_closest_z_changes.clear();
    const auto tile_reader = buffer.make_abs_tile_reader( pathfinding_lookup_options() );

    const auto scan = [&]( int z, const auto & points ) {
        for( const tripoint_bub_ms &cur : points ) {
            const auto bubble_pos = tripoint_bub_ms( cur );
            const auto abs_pos = map_local_to_abs( here, bubble_pos );
            if( partial && update_open_air ) {
                get_z_cache_open_air( z ).erase( abs_pos.xy() );
            }
            const auto cur_tile = tile_reader.get_tile( abs_pos );
            if( !cur_tile ) {
                continue;
            }
            const auto &cur_ter = cur_tile->get_ter_t();
            const auto ramp = here.ramp_offset( ramp_source, bubble_pos );

            const auto vp = here.veh_at( bubble_pos );
            if( vp && ( vp.part_with_feature( "VEHICLE_STAIRS_UP", false ) ||
                        vp.part_with_feature( "VEHICLE_STAIRS_DOWN", false ) ) ) {
                for( const auto dz : {-1, 1} ) {
                    if( const auto to = vehicle_stair_at( buffer, abs_pos, dz ).value_or( std::nullopt ) ) {
                        get_z_cache( to->z() ).push_back( {.from = abs_pos, .to = *to,
                                                           .type = ZLevelChange::Type::STAIRS} );
                    }
                }
                continue;
            }
            if( update_open_air && !buffer.has_floor( abs_pos ) ) {
                // Open air
                const auto below_us = bubble_pos + tripoint_rel_ms::below();
                const auto below_us_abs = abs_pos + tripoint_rel_ms::below();

                if( !here.inbounds_z( below_us.z() ) ) {
                    continue;
                }

                if( !passable_ter_furn_at( tile_reader, below_us_abs ) ) {
                    continue;
                };
                // We won't do vehicle checks for simplicity

                const ZLevelChange going_to_below = ZLevelChange{
                    .from = abs_pos, .to = below_us_abs, .type = Pathfinding::ZLevelChange::Type::OPEN_AIR };
                const ZLevelChange reach_from_below = ZLevelChange{
                    .from = below_us_abs, .to = abs_pos, .type = Pathfinding::ZLevelChange::Type::OPEN_AIR };

                // This is stored separately from other changes because it requires a different type of processing
                Pathfinding::get_z_cache_open_air( z ).emplace( abs_pos.xy(), Pathfinding::ZLevelChangeOpenAirPair{
                    .reach_from_below = reach_from_below, .reach_from_above = std::nullopt } );

                auto &lower_level = Pathfinding::get_z_cache_open_air( z - 1 );
                if( lower_level.contains( abs_pos.xy() ) ) {
                    lower_level[abs_pos.xy()].reach_from_above = going_to_below;
                } else {
                    lower_level.emplace( abs_pos.xy(), Pathfinding::ZLevelChangeOpenAirPair{
                        .reach_from_below = std::nullopt, .reach_from_above = going_to_below } );
                }
            } else if( cur_ter.has_flag( TFLAG_GOES_UP ) ) {
                // Stair bullshitery
                const auto above_us = bubble_pos + tripoint_rel_ms::above();

                if( !here.inbounds_z( above_us.z() ) ) {
                    continue;
                }

                // 10 to maintain parity with legacy A*
                // closest_points_first will ensure stairs above us directly will be hit first
                const auto above_us_abs = abs_pos + tripoint_rel_ms::above();
                for( const auto &maybe_stairs_abs : closest_points_first( above_us_abs, 10 ) ) {
                    const auto maybe_stairs_tile = tile_reader.get_tile( maybe_stairs_abs );
                    if( !maybe_stairs_tile ) {
                        continue;
                    }

                    if( maybe_stairs_tile->get_ter_t().has_flag( TFLAG_GOES_DOWN ) ) {
                        const ZLevelChange stairs_up = ZLevelChange{ .from = abs_pos, .to = maybe_stairs_abs,
                                                                     .type = Pathfinding::ZLevelChange::Type::STAIRS };
                        const ZLevelChange stairs_down = ZLevelChange{ .from = maybe_stairs_abs, .to = abs_pos,
                                                                       .type = Pathfinding::ZLevelChange::Type::STAIRS };
                        Pathfinding::get_z_cache( z ).push_back( stairs_down );
                        Pathfinding::get_z_cache( z + 1 ).push_back( stairs_up );
                        break;
                    }
                }
            } else if( cur_ter.has_flag( TFLAG_GOES_DOWN ) ) {
                // Ditto
                const auto below_us = cur + tripoint_below;

                if( !here.inbounds_z( below_us.z() ) ) {
                    continue;
                }

                // 10 to maintain parity with legacy A*
                // closest_points_first will ensure stairs below us directly will be hit first
                const auto below_us_abs = abs_pos + tripoint_rel_ms::below();
                for( const tripoint_abs_ms &maybe_stairs_abs : closest_points_first( below_us_abs, 10 ) ) {
                    const auto maybe_stairs_tile = tile_reader.get_tile( maybe_stairs_abs );
                    if( !maybe_stairs_tile ) {
                        continue;
                    }

                    if( maybe_stairs_tile->get_ter_t().has_flag( TFLAG_GOES_UP ) ) {
                        const ZLevelChange stairs_down = ZLevelChange{ .from = abs_pos, .to = maybe_stairs_abs,
                                                                       .type = Pathfinding::ZLevelChange::Type::STAIRS };
                        const ZLevelChange stairs_up = ZLevelChange{ .from = maybe_stairs_abs, .to = abs_pos,
                                                                     .type = Pathfinding::ZLevelChange::Type::STAIRS };
                        Pathfinding::get_z_cache( z ).push_back( stairs_up );
                        Pathfinding::get_z_cache( z - 1 ).push_back( stairs_down );
                        break;
                    }
                }
            } else if( ramp > 0 ) {
                const auto above_us = cur + tripoint_above;

                if( !here.inbounds_z( above_us.z() ) ) {
                    continue;
                }

                const ZLevelChange ramp_up = ZLevelChange{ .from = abs_pos, .to = abs_pos + tripoint_rel_ms::above(),
                                                           .type = Pathfinding::ZLevelChange::Type::RAMP };
                Pathfinding::get_z_cache( z + 1 ).push_back( ramp_up );
            } else if( ramp < 0 ) {
                const auto below_us = cur + tripoint_below;

                if( !here.inbounds_z( below_us.z() ) ) {
                    continue;
                }

                const ZLevelChange ramp_down = ZLevelChange{ .from = abs_pos, .to = abs_pos + tripoint_rel_ms::below(),
                                                             .type = Pathfinding::ZLevelChange::Type::RAMP };
                Pathfinding::get_z_cache( z - 1 ).push_back( ramp_down );
            }
        }
    };
    for( auto z = -OVERMAP_DEPTH; z <= OVERMAP_HEIGHT; ++z ) {
        if( !partial ) {
            scan( z, here.points_on_zlevel( z ) );
            continue;
        }
        const auto last = here.getmapsize() - 1;
        for( const auto &sm : point_range<point_bub_sm>( point_bub_sm::zero(), point_bub_sm( last,
                last ) ) ) {
            if( changed( sm ) ) {
                const auto bounds = project_bounds<coords::ms>( tripoint_bub_sm( sm, z ) );
                scan( z, here.points_in_rectangle( bounds.p_min, bounds.p_max ) );
            }
        }
    }

    here.clear_dirty_z_submaps();
    Pathfinding::z_area = cur_z_area;
    cached_ramp_vehicle = ramp_vehicle;
    cached_ramp_deck = ramp_deck;
    Pathfinding::z_caches_dirty = false;
    Pathfinding::z_caches_include_open_air = update_open_air;
}
/// Pathfinding: main loops
void Pathfinding::detect_culled_frontier(
    const point_abs_ms &start, const RouteSettings &route_settings,
    std::unordered_set<point_abs_ms> &out )
{
    std::unordered_set<point_abs_ms> flood_fill;
    std::vector<point_abs_ms> stack;

    flood_fill.insert( start );
    stack.push_back( start );

    // This is deliberately a depth-first search in order to fail quickly upon reaching map edge
    while( !stack.empty() ) {
        const point_abs_ms p = stack.back();
        stack.pop_back();

        for( const auto &dir : DIRS_2D ) {
            const point_abs_ms next = p + dir;
            if( !this->in_bounds( next ) ) {
                // If we reached map edge, this means we're in an unclosed area
                return;
            }
            if( flood_fill.contains( next ) ) {
                continue;
            }
            // Visited area marks a boundary. This does include tiles outside search area, eventually.
            if( this->tile_state_at( next ) != Pathfinding::State::UNVISITED ) {
                continue;
            }
            if( !this->is_in_limited_domain( start, next, route_settings ) ) {
                // Failed domain test means we've reached a virtual boundary
                // Might as well make it INACCESSIBLE as well so we don't need to redo the check again
                this->tile_state_at( next ) = Pathfinding::State::INACCESSIBLE;
                this->tile_state_modify_set.push_back( next );
                continue;
            }
            stack.push_back( next );
            flood_fill.insert( next );
            break;
        }
    }

    // We have successfully been contained
    out = std::move( flood_fill );
}

Pathfinding::ExpansionOutcome Pathfinding::expand_2d_up_to(
    const point_abs_ms &start,
    const RouteSettings &route_settings )
{
    using Frontier = std::priority_queue<val_pair, std::vector<val_pair>, pair_greater_cmp_first>;

    if( start == this->dest ) {
        // Special case where if we already are standing on the destination tile
        return ExpansionOutcome::PATH_FOUND;
    }

    const bool rebuild_needed = this->domain == MapDomain::ABSOLUTE_DOMAIN ?
                                // Do not rebuild only if and only if
                                //   cur domain is absolute and we are searching in absolute domain as well
                                route_settings.is_relative_search_domain() :
                                true;

    this->domain = route_settings.is_relative_search_domain() ?
                   MapDomain::RELATIVE_DOMAIN :
                   MapDomain::ABSOLUTE_DOMAIN;

    // We'll store h-coeff biased data here
    Frontier biased_frontier;

    if( !rebuild_needed ) {
        switch( this->tile_state_at( start ) ) {
            case Pathfinding::State::ACCESSIBLE:
                return ExpansionOutcome::PATH_FOUND;
            case Pathfinding::State::IMPASSABLE:
                return ExpansionOutcome::TARGET_INACCESSIBLE;
            case Pathfinding::State::INACCESSIBLE:
                return ExpansionOutcome::NO_PATH_EXISTS;
            case Pathfinding::State::UNVISITED:
                if( this->is_explored ) {
                    return ExpansionOutcome::NO_PATH_EXISTS;
                }
                for( const point_abs_ms &p : this->unbiased_frontier ) {
                    biased_frontier.emplace( this->get_f_biased( p, start, route_settings.h_coeff ), p );
                }
                break;
            case Pathfinding::State::BOUNDS:
                // Should not occur ever
                return ExpansionOutcome::NO_PATH_EXISTS;
        }
    } else {
        // Only reset tile state, we will reuse already calculated g-values
        this->reset_tile_state();

        biased_frontier.emplace( this->get_f_biased( this->dest, start, route_settings.h_coeff ),
                                 this->dest );
    }

    this->tile_state_at( this->dest ) = Pathfinding::State::ACCESSIBLE;
    this->p_at( this->dest ) = 0.0;
    this->g_at( this->dest ) = 0.0;
    this->unbiased_frontier.clear();

    int it = 0;

    // If this is not empty, we have encircled our target so don't bother expanding
    //   to tiles outside this area
    std::unordered_set<point_abs_ms> unculled_area;
    // If we happen to cull our search area, we'll store culled points here
    std::unordered_set<point_abs_ms> culled_frontier;
    ExpansionOutcome result = ExpansionOutcome::UNSET;

    const bool can_open_doors = !is_inf( this->settings.door_open_cost );
    const bool can_bash = this->settings.bash_strength_val > 0;
    const bool can_climb = !is_inf( this->settings.climb_cost );
    const bool care_about_mobs = this->settings.mob_presence_penalty > 0;
    const bool care_about_traps = this->settings.trap_cost > 0;
    const map &here = get_map();
    auto &buffer = MAPBUFFER_REGISTRY.get( here.get_bound_dimension() );
    const auto tile_reader = buffer.make_abs_tile_reader( pathfinding_lookup_options() );

    while( !biased_frontier.empty() ) {
        // Periodically check if `start` is enclosed
        //   and cull frontier if it is
        // This is useful to prevent exploring the whole map when target is inaccessible
        if( ++it % 200 == 0 ) {
            this->detect_culled_frontier( start, route_settings, unculled_area );
        }
        const point_abs_ms next_point = biased_frontier.top().second;

        biased_frontier.pop();

        if( !unculled_area.empty() && !unculled_area.contains( next_point ) ) {
            culled_frontier.insert( next_point );
            continue;
        }

        // These might be valid frontier points, but if they are outside of our search area, then we will not go through them this time
        if( !this->is_in_limited_domain( start, next_point, route_settings ) ) {
            // used by `detect_culled_frontier`
            this->tile_state_at( next_point ) = Pathfinding::State::INACCESSIBLE;
            this->tile_state_modify_set.push_back( next_point );
            continue;
        }

        const tripoint_abs_ms next_point_with_z = tripoint_abs_ms( next_point, this->z );
        const auto next_tile = tile_reader.get_tile_with_vehicle( next_point == this->dest ?
                               this->settings.ramp_landing.value_or( next_point_with_z ) : next_point_with_z );
        const auto next_vp = next_tile ? next_tile->vehicle_part() :
                             optional_vpart_position( std::nullopt );
        const auto *next_vehicle = next_vp ? &next_vp->vehicle() : nullptr;

        for( const auto &dir : DIRS_2D ) {
            // It's cur_point because we're working backwards from destination
            const point_abs_ms cur_point = next_point + dir;
            const tripoint_abs_ms cur_point_with_z = tripoint_abs_ms( cur_point, this->z );

            if( !this->in_bounds( cur_point ) ) {
                continue;
            }

            if( this->tile_state_at( cur_point ) != Pathfinding::State::UNVISITED ) {
                continue;
            }

            const auto maybe_new_tile = get_pathfinding_tile( tile_reader, cur_point_with_z );
            if( !maybe_new_tile ) {
                this->tile_state_at( cur_point ) = Pathfinding::State::INACCESSIBLE;
                this->tile_state_modify_set.push_back( cur_point );
                continue;
            }
            const auto &new_tile = *maybe_new_tile;
            auto *const cur_vehicle = new_tile.vehicle_ptr();
            const auto cur_vehicle_part = new_tile.part_index();

            {
                bool is_move_valid = true;

                const bool is_valid_to_step_into_veh =
                    cur_vehicle == nullptr ?
                    true :
                    cur_vehicle->allowed_move( new_tile.vehicle_part->mount(),
                                               cur_vehicle == next_vehicle ? next_vp->mount() :
                                               tripoint_mnt_veh( cur_vehicle->abs_to_mount( next_point_with_z ).xy(),
                                                       new_tile.vehicle_part->mount().z() ) );

                const bool is_valid_to_step_out_of_veh =
                    next_vehicle == nullptr ?
                    true :
                    next_vehicle->allowed_move( cur_vehicle == next_vehicle ? new_tile.vehicle_part->mount() :
                                                tripoint_mnt_veh( next_vehicle->abs_to_mount( cur_point_with_z ).xy(),
                                                        next_vp->mount().z() ), next_vp->mount() );

                is_move_valid &= is_valid_to_step_into_veh;
                is_move_valid &= is_valid_to_step_out_of_veh;

                if( !is_move_valid ) {
                    this->forbidden_moves.emplace( cur_point, next_point );
                    continue;
                }
            }

            const auto &terrain = new_tile.terrain.obj();
            const auto &furniture = new_tile.furniture.obj();
            const auto move_cost = new_tile.move_cost;

            float cur_g = this->g_at( cur_point );
            // May be false for relative search, so we'll reuse g-values there
            const bool is_g_calc_needed = cur_g == 0.0;

            if( is_g_calc_needed ) {
                bool is_diag = dir.x() != 0 && dir.y() != 0;
                cur_g += is_diag ? 0.75 * move_cost : 0.5 * move_cost;
                cur_g *= this->settings.move_cost_coeff;

                // First, check for trivial cost modifiers
                const bool is_rough = move_cost > 2;
                const bool is_sharp = terrain.has_flag( TFLAG_SHARP ) || furniture.has_flag( TFLAG_SHARP );
                const auto is_ledge = !buffer.has_floor( cur_point_with_z );
                const bool is_hazard_exempt = this->settings.hazard_exempt_tile == cur_point_with_z;

                cur_g += is_rough ? this->settings.rough_terrain_cost : 0.0;
                cur_g += is_sharp && !is_hazard_exempt ? this->settings.sharp_terrain_cost : 0.0;

                if( care_about_mobs && !std::isinf( cur_g ) ) {
                    cur_g += buffer.has_creature_at( cur_point_with_z, true ) ?
                             this->settings.mob_presence_penalty :
                             0.0;
                }

                // Ledges are traps too, but they are handled below since fliers cross them freely
                if( care_about_traps && !is_ledge && terrain.trap != tr_ledge &&
                    !is_hazard_exempt && !std::isinf( cur_g ) ) {
                    const trap &maybe_ter_trap = terrain.trap.obj();
                    const trap &maybe_trap = maybe_ter_trap.is_benign() ? new_tile.trap.obj() : maybe_ter_trap;
                    const bool is_trap = !maybe_trap.is_benign();

                    cur_g += is_trap ? this->settings.trap_cost : 0.0;
                }

                if( is_ledge && !this->settings.can_fly ) {
                    // Close ledges outright for non-fliers
                    cur_g += INFINITY;
                }

                // And finally, add a potential field extra
                if( !std::isinf( cur_g ) && this->settings.extra_g_costs.contains( cur_point ) ) {
                    cur_g += this->settings.extra_g_costs.at( cur_point );
                }

                const bool is_passable = move_cost != 0;
                float obstacle_g = 0;
                // Calculate the cost for if the tile is impassable
                while( !std::isinf( cur_g ) && !is_passable ) {
                    const bool is_climbable = terrain.has_flag( TFLAG_CLIMBABLE );
                    const bool is_door = !!terrain.open || !!furniture.open;

                    if( cur_vehicle != nullptr ) {
                        // Do processing for possible vehicle first
                        const auto vpobst = vpart_position( const_cast<vehicle &>( *cur_vehicle ),
                                                            cur_vehicle_part ).obstacle_at_part();
                        const int obstacle_part = vpobst ? vpobst->part_index() : -1;

                        if( obstacle_part >= 0 ) {
                            const bool part_is_door = cur_vehicle->part_flag( obstacle_part, VPFLAG_OPENABLE );
                            const bool part_opens_from_inside = cur_vehicle->part_flag( obstacle_part, "OPENCLOSE_INSIDE" );
                            const bool is_cur_point_inside = cur_vehicle == next_vehicle;
                            const bool valid_to_open = part_is_door && ( part_opens_from_inside ? is_cur_point_inside : true );

                            if( can_open_doors && valid_to_open ) {
                                obstacle_g = this->settings.door_open_cost;
                            } else if( can_bash ) {
                                const int htd = cur_vehicle->hits_to_destroy( obstacle_part,
                                                this->settings.bash_strength_val * this->settings.bash_strength_quanta,
                                                DT_BASH );
                                if( htd == 0 ) {
                                    // We cannot bash down this part
                                    obstacle_g = INFINITY;
                                    break;
                                } else {
                                    obstacle_g = this->settings.bash_cost * htd;
                                    break;
                                }
                            } else {
                                // Nothing can be done here. Don't bother with other checks since vehicles take priority.
                                obstacle_g = INFINITY;
                                break;
                            }
                        }
                    }

                    if( is_climbable && can_climb ) {
                        obstacle_g = this->settings.climb_cost;
                        break;
                    }
                    if( is_door && can_open_doors ) {
                        // Doors that can only be open from the inside
                        const bool door_opens_from_inside = terrain.has_flag( "OPENCLOSE_INSIDE" ) ||
                                                            furniture.has_flag( "OPENCLOSE_INSIDE" );
                        const bool is_cur_point_inside = !here.is_outside( abs_to_map_local( here,
                                                         cur_point_with_z ) );
                        const bool valid_to_open = door_opens_from_inside ? is_cur_point_inside : true;
                        if( valid_to_open ) {
                            obstacle_g = this->settings.door_open_cost;
                            break;
                        }
                    }
                    if( can_bash ) {
                        // Time to consider bashing the obstacle
                        const int rating = here.bash_rating_internal(
                                               this->settings.bash_strength_val * this->settings.bash_strength_quanta,
                                               furniture, terrain, false, cur_vehicle, cur_vehicle_part );
                        if( rating > 1 ) {
                            obstacle_g = ( 10. / rating ) * this->settings.bash_cost;
                            break;
                        } else if( rating == 1 ) {
                            // Rating == 1 implies it will take at least 10 turns to take this down
                            //   which is a very unattractive target
                            //   so we'll penalize this target a lot
                            obstacle_g = 30.0 * this->settings.bash_cost * this->settings.bash_cost * this->settings.bash_cost;
                            break;
                        }

                    }
                    // We can do nothing anymore, close the tile
                    obstacle_g = INFINITY;
                    break;
                }

                cur_g += obstacle_g;

                this->g_at( cur_point ) = cur_g;
            }

            this->p_at( cur_point ) = this->get_f_unbiased( next_point );

            // Reintroduce this point_bub_ms into frontier unless the tile is closed
            if( is_inf( cur_g ) ) {
                this->tile_state_at( cur_point ) = Pathfinding::State::IMPASSABLE;
            } else {
                this->tile_state_at( cur_point ) = Pathfinding::State::ACCESSIBLE;
                biased_frontier.push( {this->get_f_biased( cur_point, start, route_settings.h_coeff ), cur_point} );
            }

            this->map_modify_set.push_back( cur_point );
            this->tile_state_modify_set.push_back( cur_point );

            if( cur_point == start ) {
                // We have reached the target
                if( this->tile_state_at( cur_point ) == Pathfinding::State::ACCESSIBLE ) {
                    result = ExpansionOutcome::PATH_FOUND;
                } else {
                    result = ExpansionOutcome::TARGET_INACCESSIBLE;
                }
                break;
            }
        }

        if( result != ExpansionOutcome::UNSET ) {
            break;
        }
    }

    bool is_fully_explored = !route_settings.is_relative_search_domain() && biased_frontier.empty();

    // We will be rebuilding on next search anyway if we had a relative search this time
    if( this->domain == MapDomain::ABSOLUTE_DOMAIN ) {
        while( !biased_frontier.empty() ) {
            const point_abs_ms p = biased_frontier.top().second;
            biased_frontier.pop();

            this->unbiased_frontier.push_back( p );
        }
        for( const point_abs_ms &p : culled_frontier ) {
            this->unbiased_frontier.push_back( p );
        }
    }

    if( result == ExpansionOutcome::UNSET ) {
        if( is_fully_explored ) {
            this->is_explored = true;
            return ExpansionOutcome::NO_PATH_EXISTS;
        }
        return ExpansionOutcome::PATH_NOT_FOUND;
    }

    return result;
}


std::vector<tripoint_abs_ms> Pathfinding::get_route_2d(
    const point_abs_ms from, const point_abs_ms to, const int z,
    const PathfindingSettings path_settings,
    const RouteSettings route_settings )
{
    if( from == to ) {
        return std::vector<tripoint_abs_ms> { tripoint_abs_ms( from, z ), tripoint_abs_ms( to, z ) };
    }

    auto d_map_it = std::ranges::find_if(
                        Pathfinding::d_maps,
    [&to, &path_settings, z]( auto & map ) {
        return map->dest == to && map->z == z && map->settings == path_settings;
    } );

    Pathfinding *d_map;
    if( d_map_it == Pathfinding::d_maps.end() ) {
        Pathfinding::produce_d_map( to, z, path_settings );
        d_map = Pathfinding::d_maps.back().get();
    } else {
        d_map = d_map_it->get();
    }

    if( !d_map->is_in_limited_domain( from, from, route_settings ) ) {
        // This should only fail if max f-limit is failed
        return std::vector<tripoint_abs_ms>();
    }

    if( d_map->expand_2d_up_to( from, route_settings ) != ExpansionOutcome::PATH_FOUND ) {
        return std::vector<tripoint_abs_ms>();
    }

    const int chebyshev_distance = square_dist_fast(
                                       tripoint_abs_ms( from, d_map->z ),
                                       tripoint_abs_ms( d_map->dest, d_map->z ) );
    const float max_s = route_settings.max_s_coeff * chebyshev_distance;

    std::vector<tripoint_abs_ms> result;
    result.push_back( tripoint_abs_ms( from, d_map->z ) );

    point_abs_ms cur_point = from;
    float cur_cost = d_map->get_f_unbiased( cur_point );

    while( cur_point != d_map->dest ) {
        std::vector<std::pair<float, point_abs_ms>> candidates;

        for( const auto &dir : DIRS_2D ) {
            const point_abs_ms next_point = cur_point + dir;
            const bool is_in_bounds = d_map->in_bounds( next_point );
            if( !is_in_bounds ) {
                continue;
            }

            const float cost = d_map->get_f_unbiased( next_point );

            const bool is_accessible = d_map->tile_state_at( next_point ) ==
                                       Pathfinding::State::ACCESSIBLE;
            const bool is_not_forbidden = !d_map->forbidden_moves.contains( {cur_point, next_point} );

            const bool is_valid = is_accessible && is_not_forbidden;
            if( !is_valid ) {
                continue;
            };

            if( cost < cur_cost ) {
                candidates.emplace_back( cost, next_point );
            }
        }

        // This should not be likely to happen, but...
        if( candidates.empty() ) {
            // Maybe instead of looking at directly adjacent points,
            //   increase the radius until we find a gradient?
            result.clear();
            return result;
        }

        std::ranges::sort( candidates, []( auto & p1, auto & p2 ) {
            return p1.first < p2.first;
        } );

        const auto selected_pair = &candidates[route_settings.rank_weighted_rng( candidates.size() )];

        result.push_back( tripoint_abs_ms( selected_pair->second, d_map->z ) );
        cur_point = selected_pair->second;
        cur_cost = selected_pair->first;

        candidates.clear();

        // Path is too long in terms of steps taken
        if( result.size() - 2 > max_s ) {
            result.clear();
            return result;
        }
    }

    return result;
}

std::vector<tripoint_abs_ms> Pathfinding::get_route_3d(
    const tripoint_abs_ms from, const tripoint_abs_ms to,
    const PathfindingSettings path_settings,
    const RouteSettings route_settings )
{
    // We won't bother with complicated Z-level paths because that vastly, vastly increases the pathfinding cost
    // Instead, we will **only** consider taking z_changes that bring us closer to target's Z level.
    const bool we_go_up = to.z() > from.z();

    const auto &here = get_map();
    const auto target = here.veh_at( abs_to_map_local( here, to ) );
    auto ramp_source = target ? target : here.veh_at( abs_to_map_local( here, from ) );

    // Determine our Z-path
    std::vector<ZLevelChange> z_path;
    {
        tripoint_abs_ms cur_origin = to;
        point_abs_ms cur_origin_point = to.xy();

        while( cur_origin.z() != from.z() ) {
            Pathfinding::update_z_caches( path_settings.can_fly, ramp_source );
            Pathfinding::ZLevelChange best_z_change;
            std::tuple<bool, int, tripoint_abs_ms> cache_pair{ we_go_up, path_settings.z_move_type(), cur_origin };

            if( Pathfinding::cached_closest_z_changes.contains( cache_pair ) ) {
                best_z_change = Pathfinding::cached_closest_z_changes.at( cache_pair );
            } else {
                std::vector<Pathfinding::ZLevelChange> candidates;

                for( const Pathfinding::ZLevelChange &z_change : Pathfinding::get_z_cache( cur_origin.z() ) ) {
                    const auto landing = here.veh_at( abs_to_map_local( here, z_change.to ) );
                    bool can_be_taken = !landing || !ramp_source || &landing->vehicle() != &ramp_source->vehicle() ||
                                        landing->mount().z() == ramp_source->mount().z();
                    switch( z_change.type ) {
                        case Pathfinding::ZLevelChange::Type::STAIRS:
                            can_be_taken &= path_settings.can_climb_stairs || path_settings.can_fly;
                            break;
                        case Pathfinding::ZLevelChange::Type::OPEN_AIR:
                            // Open air is processed separately
                            continue;
                        case Pathfinding::ZLevelChange::Type::RAMP:
                            // Ramps can be taken by all creatures currently
                            break;
                    }

                    const bool does_not_overshoot = we_go_up ?
                                                    z_change.from.z() >= from.z() :
                                                    z_change.from.z() <= from.z();
                    const bool leads_closer_to_from = we_go_up ?
                                                      z_change.from.z() < cur_origin.z() :
                                                      z_change.from.z() > cur_origin.z();
                    if( can_be_taken && does_not_overshoot && leads_closer_to_from ) {
                        candidates.push_back( z_change );
                    }
                }

                // Now, find the best next Z level
                int best_next_z_level = to.z();
                for( const Pathfinding::ZLevelChange &z_change : candidates ) {
                    if( we_go_up ) {
                        best_next_z_level = std::min( z_change.from.z(), best_next_z_level );
                    } else {
                        best_next_z_level = std::max( z_change.from.z(), best_next_z_level );
                    }
                }

                float best_distance = INFINITY;
                for( const auto &z_change : candidates ) {
                    if( z_change.from.z() != best_next_z_level ) {
                        continue;
                    }
                    const float dist = rl_dist_exact( cur_origin, z_change.to );
                    if( dist < best_distance ) {
                        best_z_change = z_change;
                        best_distance = dist;
                    }
                }

                // Open air processing
                if( path_settings.can_fly ) {
                    std::unordered_map<point_abs_ms, ZLevelChangeOpenAirPair> &target =
                        Pathfinding::get_z_cache_open_air( cur_origin.z() );

                    // There's a rare case where no valid non-open-air way exists to this Z-level
                    //   in which case `closest_points_first` would return a INT_MAX radius of points
                    //   causing an oopsie
                    // If that's the case, we have to iterate over open airs directly instead
                    std::vector<point_abs_ms> source;
                    const bool source_is_closest_points = !std::isinf( best_distance );
                    if( source_is_closest_points ) {
                        source = closest_points_first( cur_origin_point, static_cast<int>( best_distance ) );
                    } else {
                        for( const auto &pair : target ) {
                            source.push_back( pair.first );
                        }
                    }

                    for( const point_abs_ms &p : source ) {
                        // Are we considering open airs that are already beyond our best known move?
                        //   only valid for closest_point movement since they're ordered
                        if( source_is_closest_points && square_dist( cur_origin_point, p ) > best_distance ) {
                            break;
                        }
                        if( source_is_closest_points && !target.contains( p ) ) {
                            continue;
                        }
                        Pathfinding::ZLevelChangeOpenAirPair z_pair = target[p];
                        if( we_go_up && z_pair.reach_from_below.has_value() ) {
                            const float dist = rl_dist_exact( tripoint_abs_ms( cur_origin_point, 0 ), tripoint_abs_ms( p, 0 ) );
                            if( dist < best_distance ) {
                                best_z_change = *z_pair.reach_from_below;
                                best_distance = dist;
                            }
                        } else if( !we_go_up && z_pair.reach_from_above.has_value() ) {
                            const float dist = rl_dist_exact( tripoint_abs_ms( cur_origin_point, 0 ), tripoint_abs_ms( p, 0 ) );
                            if( dist < best_distance ) {
                                best_z_change = *z_pair.reach_from_above;
                                best_distance = dist;
                            }
                        }
                    }
                }

                if( is_inf( best_distance ) ) {
                    // No trivial Z path exists, give up
                    debugmsg_of( DL::Debug, "Failed to find a trivial path across z-levels" );
                    return std::vector<tripoint_abs_ms>();
                }

                Pathfinding::cached_closest_z_changes.insert_or_assign( cache_pair, best_z_change );
            }

            const auto landing = here.veh_at( abs_to_map_local( here, best_z_change.to ) );
            z_path.push_back( best_z_change );
            if( best_z_change.type != ZLevelChange::Type::RAMP ) {
                ramp_source = here.veh_at( abs_to_map_local( here, best_z_change.from ) );
            } else if( landing.part_with_feature( VPFLAG_BOARDABLE, true ) ) {
                ramp_source = landing;
            }

            constexpr auto unreasonable_z_hops = 1000;
            if( z_path.size() > unreasonable_z_hops ) {
                debugmsg( "Failed to find a path with less than %d z-level changes", unreasonable_z_hops );
                return std::vector<tripoint_abs_ms>();
            }

            cur_origin = best_z_change.from;
            cur_origin_point = cur_origin.xy();
        }
    }

    std::unordered_set<tripoint_abs_ms> ramp_excluded;
    std::vector<tripoint_abs_ms> result;
    // Now try to construct path
    {
        point_abs_ms cur_pos = from.xy();
        while( !z_path.empty() ) {
            const Pathfinding::ZLevelChange next = z_path.back();

            auto approach_settings = path_settings;
            const auto placeholder = here.veh_at( next.from );
            const auto landing = here.veh_at( next.to );
            if( next.type == ZLevelChange::Type::RAMP && !path_settings.can_fly &&
                placeholder && landing && &placeholder->vehicle() == &landing->vehicle() &&
                placeholder->mount().z() != landing->mount().z() ) {
                approach_settings.ramp_landing = next.to;
            }

            const std::vector<tripoint_abs_ms> path_segment = Pathfinding::get_route_2d(
                        cur_pos, next.from.xy(), next.from.z(),
                        approach_settings, route_settings );
            if( path_segment.empty() ) {
                // Give up early based on our inability to path to that z-change
                result.clear();
                return result;
            }

            result.insert( result.end(), path_segment.begin(), path_segment.end() );
            // Ramps are special in that we do not step on the last tile unless we're flying
            const bool is_ramp_like = !path_settings.can_fly &&
                                      next.type == Pathfinding::ZLevelChange::Type::RAMP;
            if( is_ramp_like ) {
                ramp_excluded.insert( next.from );
            }
            cur_pos = next.to.xy();
            z_path.pop_back();
        }

        // We arrived to final Z level
        const std::vector<tripoint_abs_ms> final_segment = Pathfinding::get_route_2d(
                    cur_pos, to.xy(), to.z(),
                    path_settings, route_settings );
        if( final_segment.empty() ) {
            result.clear();
            return result;
        }
        result.insert( result.end(), final_segment.begin(), final_segment.end() );

        // Finally, remove ramp tiles
        std::erase_if( result, [&ramp_excluded]( const tripoint_abs_ms & p ) {
            return ramp_excluded.contains( p );
        } );
    }
    return result;
}

std::vector<tripoint_abs_ms> Pathfinding::route(
    tripoint_abs_ms from, tripoint_abs_ms to,
    const std::optional<PathfindingSettings> maybe_path_settings,
    const std::optional<RouteSettings> maybe_route_settings )
{
    const map &here = get_map();

    PathfindingSettings path_settings = maybe_path_settings.has_value() ? *maybe_path_settings :
                                        PathfindingSettings();
    RouteSettings route_settings = maybe_route_settings.has_value() ? *maybe_route_settings :
                                   RouteSettings();

    if( rl_dist_exact( from.raw(), to.raw() ) > route_settings.max_dist ) {
        return std::vector<tripoint_abs_ms>();
    }

    if( !here.inbounds( abs_to_map_local( here, from ) ) ||
        !here.inbounds( abs_to_map_local( here, to ) ) ) {
        return std::vector<tripoint_abs_ms>();
    }

    if( from.z() == to.z() ) {
        return Pathfinding::get_route_2d( from.xy(), to.xy(), from.z(),
                                          path_settings, route_settings );
    }
    return Pathfinding::get_route_3d( from, to, path_settings, route_settings );
};

std::vector<tripoint_bub_ms> Pathfinding::route(
    tripoint_bub_ms from, tripoint_bub_ms to,
    const std::optional<PathfindingSettings> maybe_path_settings,
    const std::optional<RouteSettings> maybe_route_settings )
{
    const map &here = get_map();

    here.clip_to_bounds( from );
    here.clip_to_bounds( to );

    const auto abs_route = Pathfinding::route( bub_to_abs( from ), bub_to_abs( to ),
                           maybe_path_settings, maybe_route_settings );
    std::vector<tripoint_bub_ms> result;
    result.reserve( abs_route.size() );
    for( const tripoint_abs_ms &p : abs_route ) {
        result.push_back( abs_to_bub( p ) );
    }
    return result;
}
