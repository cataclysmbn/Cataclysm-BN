#include "units_temperature.h"
#if defined(TILES)
#    include "action.h"
#    include "avatar.h"
#    include "cached_options.h"
#    include "calendar.h"
#    include "cata_tiles.h"
#    include "cata_utility.h"
#    include "catacharset.h"
#    include "character.h"
#    include "character_id.h"
#    include "character_state_provider.h"
#    include "clzones.h"
#    include "cuboid_rectangle.h"
#    include "cursesdef.h"
#    include "cursesport.h"
#    include "debug.h"
#    include "sdl/dynamic_atlas.h"
#    include "enchantments/enchantment_vision.h"
#    include "filesystem.h"
#    include "flag.h"
#    include "fstream_utils.h"
#    include "game.h"
#    include "game_constants.h"
#    include "init.h"
#    include "input.h"
#    include "int_id.h"
#    include "item.h"
#    include "item_factory.h"
#    include "itype.h"
#    include "json.h"
#    include "math/line.h"
#    include "make_static.h"
#    include "map/field.h"
#    include "map/field_type.h"
#    include "map/hanging_rope.h"
#    include "map/map.h"
#    include "map/mapbuffer.h"
#    include "map/mapdata.h"
#    include "map/submap.h"
#    include "map/submap_load_manager.h"
#    include "map_memory.h"
#    include "mod_tileset.h"
#    include "monster.h"
#    include "monstergenerator.h"
#    include "mtype.h"
#    include "npc.h"
#    include "options.h"
#    include "output.h"
#    include "sdl/overlay_ordering.h"
#    include "overmap/omdata.h"
#    include "overmap/overmap.h"
#    include "overmap/overmap_location.h"
#    include "overmap/overmapbuffer.h"
#    include "utils/path_info.h"
#    include "pixel_minimap.h"
#    include "player.h"
#    include "profile.h"
#    include "rect_range.h"
#    include "scent_map.h"
#    include "utils/sprite_override.h"
#    include "sdl/temperature_heatmap.h"
#    include "sdl_utils.h"
#    include "sdl/sdl_wrappers.h"
#    include "sdltiles.h"
#    include "sounds.h"
#    include "utils/string_formatter.h"
#    include "utils/string_id.h"
#    include "utils/string_utils.h"
#    include "thread_pool.h"
#    include "math/tileray.h"
#    include "tileset_loading.h"
#    include "translations.h"
#    include "trap.h"
#    include "travel/travel_destination.h"
#    include "type_id.h"
#    include "utils/memory_stream.h"
#    include "vehicle/veh_type.h"
#    include "vehicle/vehicle.h"
#    include "vehicle/vehicle_part.h"
#    include "vehicle/vpart_position.h"
#    include "weather/weather.h"
#    include "weighted_list.h"
#    include "worldfactory.h"

#    include <algorithm>
#    include <array>
#    include <bitset>
#    include <cassert>
#    include <cmath>
#    include <cstddef>
#    include <cstdint>
#    include <fstream>
#    include <future>
#    include <iterator>
#    include <limits>
#    include <memory>
#    include <mutex>
#    include <optional>
#    include <ranges>
#    include <set>
#    include <stdexcept>
#    include <string_view>
#    include <tuple>
#    include <unordered_map>
#    include <unordered_set>
#    include <utility>
#    include <vector>

#define dbg(x) DebugLogFL((x),DC::SDL)

static const efftype_id effect_ridden( "ridden" );

static const itype_id itype_corpse( "corpse" );
static const trait_id trait_INATTENTIVE( "INATTENTIVE" );

static const std::string ITEM_HIGHLIGHT( "highlight_item" );
static const std::string ZOMBIE_REVIVAL_INDICATOR( "zombie_revival_indicator" );

static const flag_id flag_TINT_NO_FG( "TINT_NO_FG" );
static const flag_id flag_TINT_NO_BG( "TINT_NO_BG" );
static const flag_id flag_TINT_NONE( "TINT_NONE" );
static const flag_id flag_HIDDEN( "HIDDEN" );

static const furn_str_id furn_f_mannequin( "f_mannequin" );

static const std::array<std::string, 8> multitile_keys = {{
        "center",
        "corner",
        "edge",
        "t_connection",
        "end_piece",
        "unconnected",
        "open",
        "broken"
    }
};

extern int fontwidth;
extern int fontheight;
static const std::string empty_string;
static const std::array<std::string, 14> TILE_CATEGORY_IDS = {{
        "", // C_NONE,
        "vehicle_part", // C_VEHICLE_PART,
        "terrain", // C_TERRAIN,
        "item", // C_ITEM,
        "furniture", // C_FURNITURE,
        "trap", // C_TRAP,
        "field", // C_FIELD,
        "lighting", // C_LIGHTING,
        "monster", // C_MONSTER,
        "bullet", // C_BULLET,
        "hit_entity", // C_HIT_ENTITY,
        "weather", // C_WEATHER,
        "overmap_terrain",
        "overmap_weather"
    }
};

namespace
{

std::string get_ascii_tile_id( const uint32_t sym, const int FG, const int BG )
{
    return std::string( { 'A', 'S', 'C', 'I', 'I', '_', static_cast<char>( sym ), static_cast<char>( FG ), static_cast<char>( BG ) } );
}

pixel_minimap_mode pixel_minimap_mode_from_string( const std::string &mode )
{
    if( mode == "solid" ) {
        return pixel_minimap_mode::solid;
    } else if( mode == "squares" ) {
        return pixel_minimap_mode::squares;
    } else if( mode == "dots" ) {
        return pixel_minimap_mode::dots;
    }

    debugmsg( "Unsupported pixel minimap mode \"" + mode + "\"." );
    return pixel_minimap_mode::solid;
}

struct draw_zone_overlay_options {
    const SDL_Renderer_Ptr &renderer;
    SDL_Rect rect;
    SDL_Color color;
    std::multimap<point, formatted_text> &overlay_strings;
    std::string name = empty_string;
    int alpha = 64;
    bool draw_label = true;
};

auto render_light_tint_from_packed( const uint32_t packed ) -> render_light_tint
{
    const auto rank = static_cast<uint8_t>( packed >> 24 );
    const auto color_rgb = packed & 0x00ffffffu;
    if( rank == 0 || color_rgb == 0 ) {
        return {};
    }

    constexpr auto alpha_base = 40.0;
    constexpr auto alpha_span = 136.0;
    const auto rank_fraction = static_cast<double>( rank ) / 255.0;
    const auto alpha_value = alpha_base + alpha_span * std::sqrt( rank_fraction );
    const auto alpha = static_cast<uint8_t>( std::clamp<int>(
                           static_cast<int>( std::lround( alpha_value ) ), 40, 176 ) );
    return render_light_tint{
        .color = SDL_Color{
            .r = static_cast<uint8_t>( color_rgb >> 16 ),
            .g = static_cast<uint8_t>( color_rgb >> 8 ),
            .b = static_cast<uint8_t>( color_rgb ),
            .a = alpha
        },
        .alpha = alpha
    };
}

struct colored_light_tint_options {
    map &here;
    const tile_search_params &tile;
    const tripoint_bub_ms &pos;
    lit_level ll = lit_level::DARK;
    bool apply_visual_effects = false;
    bool as_independent_entity = false;
    int overlay_count = 0;
    bool nv_goggles = false;
    bool env_goggles = false;
};

auto colored_light_tint_for_tile( const colored_light_tint_options &opt ) -> render_light_tint
{
    if( !colored_lighting || opt.as_independent_entity || opt.tile.category == C_OVERMAP_TERRAIN ||
        opt.tile.category == C_OVERMAP_WEATHER || opt.ll == lit_level::MEMORIZED ||
        opt.ll == lit_level::BLANK ) {
        return {};
    }
    if( opt.apply_visual_effects &&
        ( opt.nv_goggles || opt.env_goggles || g->u.is_underwater() ) ) {
        return {};
    }
    if( !opt.here.inbounds( opt.pos ) ) {
        return {};
    }

    const auto &lc = opt.here.get_cache_ref( opt.pos.z() );
    if( !lc.colored_light_cache_active || !lc.inbounds( opt.pos.xy() ) ) {
        return {};
    }
    if( opt.tile.category == C_TERRAIN && opt.here.ter( opt.pos ) == t_open_air ) {
        return {};
    }
    if( opt.tile.category == C_VEHICLE_PART && opt.overlay_count <= 0 &&
        opt.pos.z() < OVERMAP_HEIGHT ) {
        const auto &above = opt.here.get_cache_ref( opt.pos.z() + 1 );
        if( above.inbounds( opt.pos.xy() ) &&
            above.vehicle_floor_cache[above.idx( opt.pos.x(), opt.pos.y() )] ) {
            return {};
        }
    }

    return render_light_tint_from_packed( lc.colored_light_cache[lc.idx( opt.pos.x(), opt.pos.y() )] );
}

auto get_weather_screen_overlay_color() -> std::optional<SDL_Color>
{
    const weather_type_id current_weather = get_weather().weather_id;
    if( !current_weather || !current_weather->screen_color_overlay.has_value() ) {
        return std::nullopt;
    }
    SDL_Color overlay_color = static_cast<SDL_Color>( *current_weather->screen_color_overlay.color );
    overlay_color.a = static_cast<uint8_t>( current_weather->screen_color_overlay.alpha );
    return overlay_color;
}

void draw_zone_overlay( const draw_zone_overlay_options &opt )
{
    SDL_Color color = opt.color;
    color.a = static_cast<Uint8>( opt.alpha );

    constexpr auto flags = sdl_render_state_flags::draw_color | sdl_render_state_flags::blend_mode;
    const auto state = sdl_save_render_state<flags>( opt.renderer.get() );

    SetRenderDrawBlendMode( opt.renderer, SDL_BLENDMODE_BLEND );
    SetRenderDrawColor( opt.renderer, color.r, color.g, color.b, color.a );
    {
        const SDL_FRect frect{ float( opt.rect.x ), float( opt.rect.y ), float( opt.rect.w ), float( opt.rect.h ) };
        RenderFillRect( opt.renderer, &frect );
    }

    sdl_restore_render_state( opt.renderer.get(), state );

    if( opt.draw_label && !opt.name.empty() ) {
        const point center( opt.rect.x + opt.rect.w / 2, opt.rect.y + opt.rect.h / 2 );
        opt.overlay_strings.emplace( center,
                                     formatted_text( opt.name, catacurses::white, text_alignment::center ) );
    }
}

} // namespace

static int msgtype_to_tilecolor( const game_message_type type, const bool bOldMsg )
{
    const int iBold = bOldMsg ? 0 : 8;

    switch( type ) {
        case m_good:
            return iBold + catacurses::green;
        case m_bad:
            return iBold + catacurses::red;
        case m_mixed:
        case m_headshot:
            return iBold + catacurses::magenta;
        case m_neutral:
            return iBold + catacurses::white;
        case m_warning:
        case m_critical:
            return iBold + catacurses::yellow;
        case m_info:
        case m_grazing:
            return iBold + catacurses::blue;
        default:
            break;
    }

    return -1;
}

formatted_text::formatted_text( const std::string &text, const int color,
                                const direction text_direction )
    : text( text ), color( color )
{
    switch( text_direction ) {
        case direction::NORTHWEST:
        case direction::WEST:
        case direction::SOUTHWEST:
            alignment = text_alignment::right;
            break;
        case direction::NORTH:
        case direction::CENTER:
        case direction::SOUTH:
            alignment = text_alignment::center;
            break;
        default:
            alignment = text_alignment::left;
            break;
    }
}

void idle_animation_manager::prepare_for_redraw()
{
    // Forget about animations from previous frame
    present_ = false;

    if( !enabled_ ) {
        frame = 0;
        return;
    }

    // Use system clock to keep steady frame rate
    auto now = std::chrono::system_clock::now();
    auto now_ms = std::chrono::time_point_cast<std::chrono::milliseconds>( now );
    auto value = now_ms.time_since_epoch();
    // Aiming roughly at the standard 60 frames per second
    frame = value.count() / 17;
}

struct tile_render_info {
    tripoint_bub_ms pos;
    // accumulator for 3d tallness of sprites rendered here so far;
    int height_3d = 0;
    int screen_row = 0;
    lit_level ll;
    bool invisible[5];
    tile_render_info( const tripoint_bub_ms &pos, const int height_3d, const lit_level ll,
                      const bool( &invisible )[5] )
        : pos( pos ), height_3d( height_3d ), ll( ll ) {
        std::copy( invisible, invisible + 5, this->invisible );
    }
};

cata_tiles::cata_tiles( const SDL_Renderer_Ptr &renderer, const GeometryRenderer_Ptr &geometry ) :
    renderer( renderer ),
    geometry( geometry ),
    minimap( renderer, geometry )
{
    assert( renderer );

    tile_height = 0;
    tile_width = 0;
    tile_ratiox = 0;
    tile_ratioy = 0;

    in_animation = false;
    do_draw_explosion = false;
    do_draw_custom_explosion = false;
    do_draw_bullet = false;
    do_draw_hit = false;
    do_draw_line = false;
    do_draw_cursor = false;
    do_draw_highlight = false;
    do_draw_weather = false;
    do_draw_sct = false;
    do_draw_zones = false;

    nv_goggles_activated = false;
    env_goggles_activated = false;

    on_options_changed();
}

cata_tiles::~cata_tiles() = default;

void cata_tiles::on_options_changed()
{
    memory_map_mode = get_option <std::string>( "MEMORY_MAP_MODE" );

    pixel_minimap_settings settings;

    settings.mode = pixel_minimap_mode_from_string( get_option<std::string>( "PIXEL_MINIMAP_MODE" ) );
    settings.brightness = get_option<int>( "PIXEL_MINIMAP_BRIGHTNESS" );
    settings.beacon_size = get_option<int>( "PIXEL_MINIMAP_BEACON_SIZE" );
    settings.beacon_blink_interval = get_option<bool>( "ANIMATIONS" ) ?
                                     get_option<int>( "PIXEL_MINIMAP_BLINK" ) : 0;
    settings.square_pixels = get_option<bool>( "PIXEL_MINIMAP_RATIO" );
    settings.scale_to_fit = get_option<bool>( "PIXEL_MINIMAP_SCALE_TO_FIT" );

    minimap->set_settings( settings );
}

const tile_type *tileset::find_tile_type( const std::string &id ) const
{
    const auto iter = tile_ids.find( id );
    return iter != tile_ids.end() ? &iter->second : nullptr;
}

std::optional<tile_lookup_res>
tileset::find_tile_type_by_season( const std::string &id, season_type season ) const
{
    assert( season < season_type::NUM_SEASONS );
    const auto iter = tile_ids_by_season[season].find( id );

    if( iter == tile_ids_by_season[season].end() ) {
        return std::nullopt;
    }
    auto &res = iter->second;
    if( res.season_tile ) {
        return *res.season_tile;
    } else if( res.default_tile ) { // can skip this check, but just in case
        return tile_lookup_res( iter->first, *res.default_tile );
    }
    debugmsg( "empty record found in `tile_ids_by_season` for key: %s", id );
    return std::nullopt;
}

tile_type &tileset::create_tile_type( const std::string &id, tile_type &&new_tile_type )
{
    // Must overwrite existing tile
    // TODO: c++17 - replace [] + find() with insert_or_assign()
    tile_ids[id] = std::move( new_tile_type );
    auto inserted = tile_ids.find( id );

    const std::string &inserted_id = inserted->first;
    tile_type &inserted_tile = inserted->second;

    // populate cache by season
    constexpr size_t suffix_len = 15;
    constexpr char season_suffix[4][suffix_len] = {
        "_season_spring", "_season_summer", "_season_autumn", "_season_winter"
    };
    bool has_season_suffix = false;
    for( int i = 0; i < 4; i++ ) {
        if( id.ends_with( season_suffix[i] ) ) {
            has_season_suffix = true;
            // key is id without _season suffix
            season_tile_value &value = tile_ids_by_season[i][id.substr( 0,
                                       id.size() - strlen( season_suffix[i] ) )];
            // value stores reference to string id with _season suffix
            value.season_tile = tile_lookup_res( inserted_id, inserted_tile );
            break;
        }
    }
    // tile doesn't have _season suffix, add it as "default" into all four seasons
    if( !has_season_suffix ) {
        for( auto &tile_ids_for_season : tile_ids_by_season ) {
            tile_ids_for_season[id].default_tile = &inserted_tile;
        }
    }

    return inserted_tile;
}

#if defined(DYNAMIC_ATLAS)
namespace
{

/// A tileset loading with its base phase on a pool worker, see @ref tileset_loading::start_ahead.
struct ahead_load {
    std::string tileset_id;
    std::unique_ptr<tileset> ts;
    std::unique_ptr<tileset_loader> loader;
    std::future<void> base_loaded;
};

auto pending_ahead_load() -> std::optional<ahead_load> & // *NOPAD*
{
    static auto pending = std::optional<ahead_load> {};
    return pending;
}

/// Takes the pending ahead load after its base phase when it is a load of `tileset_id`, and
/// rethrows the exception of that base phase. The base phase loads no mod tileset, so the mod list
/// of the load does not matter. Leaves a load of another tileset to
/// @ref tileset_loading::discard_ahead.
auto take_ahead_load( const std::string &tileset_id ) -> std::optional<ahead_load>
{
    auto &pending = pending_ahead_load();
    if( !pending || pending->tileset_id != tileset_id ) {
        return std::nullopt;
    }
    auto ahead = std::exchange( pending, std::nullopt );
    ahead->base_loaded.get();
    return ahead;
}

/// Starts the base phase of loading `tileset_id` for the active world on a pool worker, when
/// `context` needs that load. Returns true when the base phase is started.
auto start_base_phase_ahead( const cata_tiles &context, const std::string &tileset_id ) -> bool
{
    auto &pool = get_thread_pool();
    // Without workers, the pool would run the base phase right here.
    if( pool.num_workers() == 0 || !world_generator || !world_generator->active_world ) {
        return false;
    }
    const auto &mod_list = world_generator->active_world->info->active_mod_order;
    if( !context.needs_tileset_load( tileset_id, mod_list ) ) {
        return false;
    }
    // discard_ahead ran at the end of the previous data load.
    assert( !pending_ahead_load() );
    auto ts = std::make_unique<tileset>();
    auto loader = std::make_unique<tileset_loader>( *ts, get_sdl_renderer() );
    // The base phase never waits for a queued decode: take_image decodes an image that no worker
    // has started.
    auto base_loaded = pool.submit_returning( [loader = loader.get(), tileset_id]() {
        loader->load_base( { .tileset_id = tileset_id } );
    } );
    pending_ahead_load() = ahead_load{
        .tileset_id = tileset_id,
        .ts = std::move( ts ),
        .loader = std::move( loader ),
        .base_loaded = std::move( base_loaded ),
    };
    return true;
}

} // namespace
#endif

auto cata_tiles::needs_tileset_load( const std::string &tileset_id,
                                     const std::vector<mod_id> &mod_list ) const -> bool
{
    return !tileset_ptr ||
           get_option<bool>( "FORCE_TILESET_RELOAD" ) ||
           tileset_ptr->get_tileset_id() != tileset_id ||
           tileset_mod_list_stamp != mod_list;
}

void cata_tiles::load_tileset(
    const std::string &tileset_id,
    const std::vector<mod_id> &mod_list,
    const bool precheck,
    const bool force,
    const bool pump_events
)
{
    if( !force && !needs_tileset_load( tileset_id, mod_list ) ) {
        return;
    }
    // Load the tileset into a separate instance and only set this->tileset_ptr
    // when the loading has succeeded.
    std::unique_ptr<tileset> new_tileset_ptr;
#if defined(DYNAMIC_ATLAS)
    // After a precheck, keep the ahead load for the full load.
    if( auto ahead = precheck ? std::nullopt : take_ahead_load( tileset_id ) ) {
        ahead->loader->finish_load( pump_events );
        new_tileset_ptr = std::move( ahead->ts );
    }
#endif
    if( !new_tileset_ptr ) {
        new_tileset_ptr = std::make_unique<tileset>();
        tileset_loader( *new_tileset_ptr, renderer ).load( tileset_id, precheck, pump_events );
    }
    tileset_ptr = std::move( new_tileset_ptr );
    tileset_mod_list_stamp = mod_list;
    tile_iso = tileset_ptr->is_iso();
    if( tilecontext.get() == this ) {
        ::tile_iso = tile_iso;
        tileset_mutation_overlay_ordering = tileset_ptr->get_mutation_overlay_ordering();
    }

    set_draw_scale( 16 );

    minimap->set_type( tile_iso ? pixel_minimap_type::iso : pixel_minimap_type::ortho );
}

void cata_tiles::reinit()
{
    set_draw_scale( 16 );
    RenderClear( renderer );
}

static void get_tile_information( const std::string &config_path, std::string &json_path,
                                  std::string &tileset_path )
{
    const std::string default_json = PATH_INFO::defaulttilejson();
    const std::string default_tileset = PATH_INFO::defaulttilepng();

    // Get JSON and TILESET vars from config
    const auto reader = [&]( std::istream & fin ) {
        while( !fin.eof() ) {
            std::string sOption;
            fin >> sOption;

            if( sOption.empty() ) {
                getline( fin, sOption );
            } else if( sOption[0] == '#' ) {
                // Skip comment
                getline( fin, sOption );
            } else if( sOption.find( "JSON" ) != std::string::npos ) {
                fin >> json_path;
                dbg( DL::Info ) << "JSON path set to [" << json_path << "].";
            } else if( sOption.find( "TILESET" ) != std::string::npos ) {
                fin >> tileset_path;
                dbg( DL::Info ) << "TILESET path set to [" << tileset_path << "].";
            } else {
                getline( fin, sOption );
            }
        }
    };

    if( !read_from_file( config_path, reader ) ) {
        json_path = default_json;
        tileset_path = default_tileset;
    }

    if( json_path.empty() ) {
        json_path = default_json;
        dbg( DL::Info ) << "JSON set to default [" << json_path << "].";
    }
    if( tileset_path.empty() ) {
        tileset_path = default_tileset;
        dbg( DL::Info ) << "TILESET set to default [" << tileset_path << "].";
    }
}

static size_t get_surface_hash( SDL_Surface *surf, const SDL_Rect *rect )
{

    if( SDL_MUSTLOCK( surf ) ) {
        SDL_LockSurface( surf );
    }

    SDL_Rect rr;
    if( rect == nullptr ) {
        rr = {0, 0, surf->w, surf->h};
        rect = &rr;
    }

    size_t hash = 0;
    cata::hash_combine( hash, rect->w );
    cata::hash_combine( hash, rect->h );

    const int dx = rect->w;
    const int dy = rect->h;

    // Hash whole rows at a time: hashing pixel by pixel dominated tileset loading.
    for( int y = 0; y < dy; ++y ) {
        const auto offset = static_cast<uint32_t>( ( ( y + rect->y ) * surf->w ) + rect->x );
        const auto *const row = reinterpret_cast<const char *>(
                                    static_cast<const uint32_t *>( surf->pixels ) + offset );
        cata::hash_combine( hash, std::string_view( row, static_cast<size_t>( dx ) * sizeof( uint32_t ) ) );
    }

    if( SDL_MUSTLOCK( surf ) ) {
        SDL_LockSurface( surf );
    }

    return hash;
}

template<bool SkipTransparent = true, typename FilterFn>
static void
apply_color_filter(
    SDL_Surface *dst, const SDL_Rect &dstRect,
    SDL_Surface *src, const SDL_Rect &srcRect,
    FilterFn filter_func )
{
    assert( dst );

    if( SDL_MUSTLOCK( dst ) ) {
        SDL_LockSurface( dst );
    }
    if( SDL_MUSTLOCK( src ) ) {
        SDL_LockSurface( src );
    }

    const int dx = std::min( dstRect.w, srcRect.w );
    const int dy = std::min( dstRect.h, srcRect.h );

    for( int y = 0; y < dy; ++y ) {

        const auto dst_offset = static_cast<uint32_t>( ( ( y + dstRect.y ) * dst->w ) + dstRect.x );
        const auto src_offset = static_cast<uint32_t>( ( ( y + srcRect.y ) * src->w ) + srcRect.x );

        auto pDst = static_cast<SDL_Color *>( dst->pixels ) + dst_offset;
        auto pSrc = static_cast<SDL_Color *>( src->pixels ) + src_offset;

        for( int x = 0; x < dx; ++x, ++pDst, ++pSrc ) {
            if constexpr( SkipTransparent ) {
                if( pSrc->a == 0x00 ) {
                    *pDst = {0, 0, 0, 0};
                }
            }
            *pDst = filter_func( *pSrc );
        }
    }

    if( SDL_MUSTLOCK( dst ) ) {
        SDL_UnlockSurface( dst );
    }
    if( SDL_MUSTLOCK( src ) ) {
        SDL_UnlockSurface( src );
    }
}

template<bool SkipTransparent = true, typename BlendFn>
static void apply_blend_filter(
    SDL_Surface *dst, const SDL_Rect &dstRect,
    SDL_Surface *srcA, const SDL_Rect &srcRectA,
    SDL_Surface *srcB, const SDL_Rect &srcRectB,
    BlendFn blend_func )
{
    assert( dst );
    assert( srcA );
    assert( srcB );

    if( SDL_MUSTLOCK( dst ) ) {
        SDL_LockSurface( dst );
    }
    if( SDL_MUSTLOCK( srcA ) ) {
        SDL_LockSurface( srcA );
    }
    if( SDL_MUSTLOCK( srcB ) ) {
        SDL_LockSurface( srcB );
    }

    const int dx = std::min( dstRect.w, std::min( srcRectA.w, srcRectB.w ) );
    const int dy = std::min( dstRect.h, std::min( srcRectA.h, srcRectB.h ) );

    for( int y = 0; y < dy; ++y ) {

        const auto dst_offset = static_cast<uint32_t>( ( ( y + dstRect.y ) * dst->w ) + dstRect.x );
        const auto srcA_offset = static_cast<uint32_t>( ( ( y + srcRectA.y ) * srcA->w ) + srcRectA.x );
        const auto srcB_offset = static_cast<uint32_t>( ( ( y + srcRectB.y ) * srcB->w ) + srcRectB.x );

        auto pDst = static_cast<SDL_Color *>( dst->pixels ) + dst_offset;
        auto pSrcA = static_cast<SDL_Color *>( srcA->pixels ) + srcA_offset;
        auto pSrcB = static_cast<SDL_Color *>( srcB->pixels ) + srcB_offset;

        for( int x = 0; x < dx; ++x, ++pDst, ++pSrcA, ++pSrcB ) {
            if constexpr( SkipTransparent ) {
                if( pSrcA->a == 0x00 || pSrcB->a == 0x00 ) {
                    *pDst = {0, 0, 0, 0};
                }
            }
            *pDst = blend_func( *pSrcA, *pSrcB );
        }
    }

    if( SDL_MUSTLOCK( dst ) ) {
        SDL_UnlockSurface( dst );
    }
    if( SDL_MUSTLOCK( srcA ) ) {
        SDL_UnlockSurface( srcA );
    }
    if( SDL_MUSTLOCK( srcB ) ) {
        SDL_UnlockSurface( srcB );
    }
}

template<bool SkipTransparent = true, typename FilterFn>
static SDL_Surface_Ptr apply_color_filter_blit_copy(
    const SDL_Surface_Ptr &src, FilterFn filter_func )
{
    assert( src );
    SDL_Surface_Ptr dst = create_surface_32( src->w, src->h );
    assert( dst );
    throwErrorIf(
        !SDL_BlitSurface( src.get(), nullptr, dst.get(), nullptr ),
        "SDL_BlitSurface failed"
    );

    auto pix = static_cast<SDL_Color *>( dst->pixels );

    for( int y = 0, ey = dst->h; y < ey; ++y ) {
        for( int x = 0, ex = dst->w; x < ex; ++x, ++pix ) {
            if constexpr( SkipTransparent ) {
                if( pix->a == 0x00 ) {
                    continue;
                }
            }
            *pix = filter_func( *pix );
        }
    }

    return dst;
}

static bool is_contained( const SDL_Rect &smaller, const SDL_Rect &larger )
{
    return smaller.x >= larger.x &&
           smaller.y >= larger.y &&
           smaller.x + smaller.w <= larger.x + larger.w &&
           smaller.y + smaller.h <= larger.y + larger.h;
}

/**
 * Creates an identity UV surface for the given dimensions.
 * In offset mode, all pixels are (127, 127) meaning no displacement.
 * In normalized mode, pixels map directly to their own coordinates.
 */
static SDL_Surface_Ptr create_identity_uv_surface( int w, int h, bool offset_mode )
{
    SDL_Surface_Ptr surf = create_surface_32( w, h );
    if( !surf ) {
        return nullptr;
    }

    if( SDL_MUSTLOCK( surf.get() ) ) {
        SDL_LockSurface( surf.get() );
    }

    for( int y = 0; y < h; ++y ) {
        for( int x = 0; x < w; ++x ) {
            Uint8 r, g;
            if( offset_mode ) {
                // 127,127 = no offset (neutral)
                r = 127;
                g = 127;
            } else {
                // Normalized: map coordinates directly (G inverted for bottom-left origin)
                r = static_cast<Uint8>( w > 1 ? x * 255 / ( w - 1 ) : 0 );
                g = static_cast<Uint8>( h > 1 ? 255 - y * 255 / ( h - 1 ) : 255 );
            }
            set_pixel_rgba( surf.get(), x, y, r, g, 0, 255 );
        }
    }

    if( SDL_MUSTLOCK( surf.get() ) ) {
        SDL_UnlockSurface( surf.get() );
    }

    return surf;
}

/**
 * Chains a UV modifier onto an existing composite.
 * In offset mode, offsets are added together.
 * In normalized mode, the modifier is used to look up coordinates in the composite.
 */
[[maybe_unused]] static void chain_uv_modifier(
    SDL_Surface *composite,
    SDL_Surface *modifier,
    bool offset_mode )
{
    if( !composite || !modifier ) {
        return;
    }

    const int w = std::min( composite->w, modifier->w );
    const int h = std::min( composite->h, modifier->h );

    if( SDL_MUSTLOCK( composite ) ) {
        SDL_LockSurface( composite );
    }
    if( SDL_MUSTLOCK( modifier ) ) {
        SDL_LockSurface( modifier );
    }

    // Temporary copy to avoid reading modified values during iteration
    struct uv_pixel {
        Uint8 r, g;
    };
    std::vector<uv_pixel> temp_pixels( w * h );

    for( int y = 0; y < h; ++y ) {
        for( int x = 0; x < w; ++x ) {
            // Read composite pixel
            Uint8 comp_r, comp_g, comp_b, comp_a;
            get_pixel_rgba( composite, x, y, comp_r, comp_g, comp_b, comp_a );

            // Read modifier pixel
            Uint8 mod_r, mod_g, mod_b, mod_a;
            get_pixel_rgba( modifier, x, y, mod_r, mod_g, mod_b, mod_a );

            uv_pixel &result = temp_pixels[y * w + x];

            if( offset_mode ) {
                // Add offsets together (can temporarily exceed bounds)
                int new_r = static_cast<int>( comp_r ) + ( static_cast<int>( mod_r ) - 127 );
                int new_g = static_cast<int>( comp_g ) + ( static_cast<int>( mod_g ) - 127 );
                result.r = static_cast<Uint8>( std::clamp( new_r, 0, 255 ) );
                result.g = static_cast<Uint8>( std::clamp( new_g, 0, 255 ) );
            } else {
                // Normalized: the modifier's UV encodes positions relative to its own
                // dimensions. Convert to composite space (here at origin, so dst=0).
                int sample_x = modifier->w > 1 ? ( mod_r * ( modifier->w - 1 ) + 127 ) / 255 : 0;
                int sample_y = modifier->h > 1 ? ( ( 255 - mod_g ) * ( modifier->h - 1 ) + 127 ) / 255 : 0;
                sample_x = std::clamp( sample_x, 0, composite->w - 1 );
                sample_y = std::clamp( sample_y, 0, composite->h - 1 );

                Uint8 sampled_r, sampled_g, sampled_b, sampled_a;
                get_pixel_rgba( composite, sample_x, sample_y, sampled_r, sampled_g, sampled_b, sampled_a );

                result.r = sampled_r;
                result.g = sampled_g;
            }
        }
    }

    // Copy results back to composite
    for( int y = 0; y < h; ++y ) {
        for( int x = 0; x < w; ++x ) {
            const uv_pixel &p = temp_pixels[y * w + x];
            set_pixel_rgba( composite, x, y, p.r, p.g, 0, 255 );
        }
    }

    if( SDL_MUSTLOCK( composite ) ) {
        SDL_UnlockSurface( composite );
    }
    if( SDL_MUSTLOCK( modifier ) ) {
        SDL_UnlockSurface( modifier );
    }
}

/** Chains a UV modifier onto composite at a specific position. */
static void chain_uv_modifier_at(
    SDL_Surface *composite,
    SDL_Surface *modifier,
    bool offset_mode,
    int dst_x,
    int dst_y )
{
    if( !composite || !modifier ) {
        return;
    }

    if( SDL_MUSTLOCK( composite ) ) {
        SDL_LockSurface( composite );
    }
    if( SDL_MUSTLOCK( modifier ) ) {
        SDL_LockSurface( modifier );
    }

    // Calculate the overlap region
    const int start_x = std::max( 0, dst_x );
    const int start_y = std::max( 0, dst_y );
    const int end_x = std::min( composite->w, dst_x + modifier->w );
    const int end_y = std::min( composite->h, dst_y + modifier->h );

    if( start_x >= end_x || start_y >= end_y ) {
        // No overlap
        if( SDL_MUSTLOCK( composite ) ) {
            SDL_UnlockSurface( composite );
        }
        if( SDL_MUSTLOCK( modifier ) ) {
            SDL_UnlockSurface( modifier );
        }
        return;
    }

    const int overlap_w = end_x - start_x;
    const int overlap_h = end_y - start_y;

    struct uv_pixel {
        Uint8 r, g, a;
    };
    std::vector<uv_pixel> temp_pixels( overlap_w * overlap_h );

    for( int y = 0; y < overlap_h; ++y ) {
        for( int x = 0; x < overlap_w; ++x ) {
            const int comp_x = start_x + x;
            const int comp_y = start_y + y;
            const int mod_x = comp_x - dst_x;
            const int mod_y = comp_y - dst_y;

            // Read composite pixel
            Uint8 comp_r, comp_g, comp_b, comp_a;
            get_pixel_rgba( composite, comp_x, comp_y, comp_r, comp_g, comp_b, comp_a );

            // Read modifier pixel
            Uint8 mod_r, mod_g, mod_b, mod_a;
            get_pixel_rgba( modifier, mod_x, mod_y, mod_r, mod_g, mod_b, mod_a );

            uv_pixel &result = temp_pixels[y * overlap_w + x];

            // If modifier alpha is 0, mark this pixel as transparent (discard)
            if( mod_a == 0 ) {
                result.r = 0;
                result.g = 0;
                result.a = 0;
                continue;
            }

            if( offset_mode ) {
                // Add offsets together
                int new_r = static_cast<int>( comp_r ) + ( static_cast<int>( mod_r ) - 127 );
                int new_g = static_cast<int>( comp_g ) + ( static_cast<int>( mod_g ) - 127 );
                result.r = static_cast<Uint8>( std::clamp( new_r, 0, 255 ) );
                result.g = static_cast<Uint8>( std::clamp( new_g, 0, 255 ) );
                result.a = 255;
            } else {
                // Normalized: the modifier's UV encodes target positions relative to the
                // modifier's own coordinate space. Convert to composite space by adding
                // the destination offset.
                int sample_x_in_mod = modifier->w > 1 ? ( mod_r * ( modifier->w - 1 ) + 127 ) / 255 : 0;
                int sample_y_in_mod = modifier->h > 1 ? ( ( 255 - mod_g ) * ( modifier->h - 1 ) + 127 ) / 255 : 0;
                int sample_x = dst_x + sample_x_in_mod;
                int sample_y = dst_y + sample_y_in_mod;
                sample_x = std::clamp( sample_x, 0, composite->w - 1 );
                sample_y = std::clamp( sample_y, 0, composite->h - 1 );

                Uint8 sampled_r, sampled_g, sampled_b, sampled_a;
                get_pixel_rgba( composite, sample_x, sample_y, sampled_r, sampled_g, sampled_b, sampled_a );

                result.r = sampled_r;
                result.g = sampled_g;
                result.a = 255;
            }
        }
    }

    // Copy results back to composite
    for( int y = 0; y < overlap_h; ++y ) {
        for( int x = 0; x < overlap_w; ++x ) {
            const int comp_x = start_x + x;
            const int comp_y = start_y + y;
            const uv_pixel &p = temp_pixels[y * overlap_w + x];
            set_pixel_rgba( composite, comp_x, comp_y, p.r, p.g, 0, p.a );
        }
    }

    if( SDL_MUSTLOCK( composite ) ) {
        SDL_UnlockSurface( composite );
    }
    if( SDL_MUSTLOCK( modifier ) ) {
        SDL_UnlockSurface( modifier );
    }
}

/**
 * Applies a UV modifier to a source surface, producing a remapped result.
 * Each pixel is sampled from a location determined by the UV modifier.
 */
static void apply_uv_remap(
    SDL_Surface *dst, const SDL_Rect &dstRect,
    SDL_Surface *src, const SDL_Rect &srcRect,
    SDL_Surface *uv_modifier,
    const point uv_modifier_offset,
    const bool offset_mode,
    const point sprite_offset,
    const point output_offset,  // Offset of output rect relative to sprite origin (for expanded output)
    const int std_tile_w [[maybe_unused]],
    const int std_tile_h [[maybe_unused]],
    color_pixel_function_pointer color_func = nullptr )
{
    if( !dst || !src || !uv_modifier ) {
        return;
    }

    // Copy source to a temporary surface for consistent pixel format
    SDL_Surface_Ptr src_copy = create_surface_32( srcRect.w, srcRect.h );
    if( !src_copy ) {
        return;
    }
    SDL_SetSurfaceBlendMode( src, SDL_BLENDMODE_NONE );
    SDL_Rect src_copy_rect = { 0, 0, srcRect.w, srcRect.h };
    SDL_BlitSurface( src, const_cast<SDL_Rect *>( &srcRect ), src_copy.get(), &src_copy_rect );

    if( SDL_MUSTLOCK( dst ) ) {
        SDL_LockSurface( dst );
    }
    if( SDL_MUSTLOCK( src_copy.get() ) ) {
        SDL_LockSurface( src_copy.get() );
    }
    if( SDL_MUSTLOCK( uv_modifier ) ) {
        SDL_LockSurface( uv_modifier );
    }

    // Clear the destination to transparent
    for( int y = 0; y < dstRect.h; ++y ) {
        for( int x = 0; x < dstRect.w; ++x ) {
            set_pixel_rgba( dst, x + dstRect.x, y + dstRect.y, 0, 0, 0, 0 );
        }
    }

    // Iterate over UV modifier bounds
    // output_offset tells us where the output rect starts relative to sprite origin
    // So a pixel at UV position (uv_x, uv_y) maps to:
    //   - tile-relative position: uv_modifier_offset + (uv_x, uv_y)
    //   - sprite-local position: tile-relative - sprite_offset
    //   - output position: sprite-local - output_offset
    for( int uv_y = 0; uv_y < uv_modifier->h; ++uv_y ) {
        for( int uv_x = 0; uv_x < uv_modifier->w; ++uv_x ) {
            // Position relative to standard tile origin
            const int tile_rel_x = uv_modifier_offset.x + uv_x;
            const int tile_rel_y = uv_modifier_offset.y + uv_y;

            // Position relative to sprite origin
            const int sprite_local_x = tile_rel_x - sprite_offset.x;
            const int sprite_local_y = tile_rel_y - sprite_offset.y;

            // Position in output rect (accounting for output offset)
            const int dst_x = sprite_local_x - output_offset.x;
            const int dst_y = sprite_local_y - output_offset.y;

            // Skip if outside destination rect
            if( dst_x < 0 || dst_x >= dstRect.w || dst_y < 0 || dst_y >= dstRect.h ) {
                continue;
            }

            Uint8 uv_r, uv_g, uv_b, uv_a;
            get_pixel_rgba( uv_modifier, uv_x, uv_y, uv_r, uv_g, uv_b, uv_a );

            // Alpha=0 means render transparent
            if( uv_a == 0 ) {
                set_pixel_rgba( dst, dst_x + dstRect.x, dst_y + dstRect.y, 0, 0, 0, 0 );
                continue;
            }

            int src_x, src_y;
            if( offset_mode ) {
                // Offset mode: 127 = neutral, apply offset from sprite-local position
                src_x = sprite_local_x + ( static_cast<int>( uv_r ) - 127 );
                src_y = sprite_local_y + ( static_cast<int>( uv_g ) - 127 );
            } else {
                // Normalized mode: UV maps to modifier bounds, then to sprite coords (G inverted)
                int uv_target_x = uv_modifier->w > 1 ? ( uv_r * ( uv_modifier->w - 1 ) + 127 ) / 255 : 0;
                int uv_target_y = uv_modifier->h > 1 ? ( ( 255 - uv_g ) * ( uv_modifier->h - 1 ) + 127 ) / 255 : 0;
                int target_rel_x = uv_modifier_offset.x + uv_target_x;
                int target_rel_y = uv_modifier_offset.y + uv_target_y;
                src_x = target_rel_x - sprite_offset.x;
                src_y = target_rel_y - sprite_offset.y;
            }

            if( src_x < 0 || src_x >= srcRect.w || src_y < 0 || src_y >= srcRect.h ) {
                set_pixel_rgba( dst, dst_x + dstRect.x, dst_y + dstRect.y, 0, 0, 0, 0 );
            } else {
                Uint8 sr, sg, sb, sa;
                get_pixel_rgba( src_copy.get(), src_x, src_y, sr, sg, sb, sa );
                if( color_func && sa > 0 ) {
                    SDL_Color c = color_func( SDL_Color{ sr, sg, sb, sa } );
                    sr = c.r;
                    sg = c.g;
                    sb = c.b;
                    sa = c.a;
                }
                set_pixel_rgba( dst, dst_x + dstRect.x, dst_y + dstRect.y, sr, sg, sb, sa );
            }
        }
    }

    // Fill areas outside UV modifier bounds but inside sprite bounds with original pixels
    for( int y = 0; y < srcRect.h; ++y ) {
        for( int x = 0; x < srcRect.w; ++x ) {
            // Position relative to standard tile origin
            const int tile_rel_x = x + sprite_offset.x;
            const int tile_rel_y = y + sprite_offset.y;

            // Position within UV modifier surface
            const int uv_check_x = tile_rel_x - uv_modifier_offset.x;
            const int uv_check_y = tile_rel_y - uv_modifier_offset.y;

            const bool in_uv_bounds = uv_check_x >= 0 && uv_check_x < uv_modifier->w &&
                                      uv_check_y >= 0 && uv_check_y < uv_modifier->h;

            if( !in_uv_bounds ) {
                // Outside UV bounds: pass-through original pixel
                // Map sprite-local (x, y) to output position
                const int dst_x = x - output_offset.x;
                const int dst_y = y - output_offset.y;
                if( dst_x >= 0 && dst_x < dstRect.w && dst_y >= 0 && dst_y < dstRect.h ) {
                    Uint8 sr, sg, sb, sa;
                    get_pixel_rgba( src_copy.get(), x, y, sr, sg, sb, sa );
                    if( color_func && sa > 0 ) {
                        SDL_Color c = color_func( SDL_Color{ sr, sg, sb, sa } );
                        sr = c.r;
                        sg = c.g;
                        sb = c.b;
                        sa = c.a;
                    }
                    set_pixel_rgba( dst, dst_x + dstRect.x, dst_y + dstRect.y, sr, sg, sb, sa );
                }
            }
        }
    }

    if( SDL_MUSTLOCK( dst ) ) {
        SDL_UnlockSurface( dst );
    }
    if( SDL_MUSTLOCK( src_copy.get() ) ) {
        SDL_UnlockSurface( src_copy.get() );
    }
    if( SDL_MUSTLOCK( uv_modifier ) ) {
        SDL_UnlockSurface( uv_modifier );
    }
}

bool tileset_loader::copy_surface_to_texture( const SDL_Surface_Ptr &surf, const point offset,
        std::vector<texture> &target ) const
{
    assert( surf );
    const rect_range<SDL_Rect> input_range(
        sprite_width, sprite_height,
        point( surf->w / sprite_width, surf->h / sprite_height ) );

    const std::shared_ptr<SDL_Texture> texture_ptr =
        CreateTextureFromSurface( renderer, surf );
    if( !texture_ptr ) {
        return false;
    }

    for( const SDL_Rect rect : input_range ) {
        assert( offset.x % sprite_width == 0 );
        assert( offset.y % sprite_height == 0 );
        const point pos( offset + point( rect.x, rect.y ) );
        assert( pos.x % sprite_width == 0 );
        assert( pos.y % sprite_height == 0 );
        const size_t index =
            this->offset + ( pos.x / sprite_width ) +
            ( pos.y / sprite_height ) * ( tile_atlas_width / sprite_width );
        assert( index < target.size() );
        assert( target[index].dimension() == std::make_pair( 0, 0 ) );
        target[index] = texture( texture_ptr, rect );
    }
    return true;
}

bool tileset_loader::copy_surface_to_dynamic_atlas(
    const SDL_Surface_Ptr &surf, const point offset )
{
#if !defined(DYNAMIC_ATLAS)
    return false;
#else
    assert( surf );
    const rect_range<SDL_Rect> input_range(
        sprite_width,
        sprite_height,
        point( surf->w / sprite_width, surf->h / sprite_height )
    );

    // Stage each sprite on a plain surface, because the staging area of the atlas creates a
    // texture, and a pool worker must not.
    const auto staging = create_surface_32( sprite_width, sprite_height );
    auto *const st_surf = staging.get();
    const auto st_sub_rect = SDL_Rect{ 0, 0, sprite_width, sprite_height };
    SDL_SetSurfaceBlendMode( st_surf, SDL_BLENDMODE_NONE );

    SDL_SetSurfaceBlendMode( surf.get(), SDL_BLENDMODE_NONE );

    for( const SDL_Rect src_rect : input_range ) {
        assert( offset.x % sprite_width == 0 );
        assert( offset.y % sprite_height == 0 );

        const point pos( offset + point( src_rect.x, src_rect.y ) );
        assert( pos.x % sprite_width == 0 );
        assert( pos.y % sprite_height == 0 );

        const int index =
            this->offset + ( pos.x / sprite_width ) +
            ( pos.y / sprite_height ) * ( tile_atlas_width / sprite_width );

        SDL_FillSurfaceRect( st_surf, &st_sub_rect,
                             SDL_MapRGBA( SDL_GetPixelFormatDetails( st_surf->format ),
                                          nullptr, 255, 255, 255, 0 ) );
        SDL_BlitSurface( surf.get(), &src_rect, st_surf, &st_sub_rect );

        const auto surf_hash = get_surface_hash( st_surf, &st_sub_rect );

        const auto sprite = ts.tileset_atlas->place_sprite( {
            .width = sprite_width,
            .height = sprite_height,
            .id = surf_hash,
            .blit = [&]( SDL_Surface * dstSurf, const SDL_Rect * dstRect )
            {
                SDL_BlitSurface( st_surf, &st_sub_rect, dstSurf, dstRect );
            },
        } );
        placed_sprites.push_back( { .index = index, .sprite = sprite } );
    }

    return true;
#endif
}

static color_pixel_function_pointer get_pixel_function( const tileset_fx_type &type )
{
    switch( type ) {
        case tileset_fx_type::shadow:
            return get_color_pixel_function( "color_pixel_grayscale" );
            break;
        case tileset_fx_type::night:
            return get_color_pixel_function( "color_pixel_nightvision" );
            break;
        case tileset_fx_type::overexposed:
            return get_color_pixel_function( "color_pixel_overexposed" );
            break;
        case tileset_fx_type::underwater:
            return get_color_pixel_function( "color_pixel_underwater" );
            break;
        case tileset_fx_type::underwater_dark:
            return get_color_pixel_function( "color_pixel_underwater_dark" );
            break;
        case tileset_fx_type::memory:
            return get_color_pixel_function( tilecontext->memory_map_mode );
            break;
        case tileset_fx_type::z_overlay:
            return get_color_pixel_function( "color_pixel_zoverlay" );
            break;
        default:
            return get_color_pixel_function( "color_pixel_copy" );
            break;
    }
}

template<typename T, typename U, U max_t = std::numeric_limits<U>::max()>
static T ilerp( const T a, const T b, const U t )
{
    return ( ( b * t ) + ( a * ( max_t - t ) ) ) / max_t;
};

static void apply_surf_blend_effect(
    SDL_Surface *staging, const tint_config &tint, const bool use_mask,
    const SDL_Rect &dstRect, const SDL_Rect &srcRect, const SDL_Rect &maskRect )
{
    ZoneScoped;

    const auto blend_op = [&tint]( const SDL_Color base, const SDL_Color target,
    std::optional<SDL_Color> mask = std::nullopt ) -> SDL_Color {
        SDL_Color col;

        switch( tint.blend_mode )
        {
            case tint_blend_mode::additive: {
                col = RGBColor{
                    static_cast<uint8_t>( std::min<int>( base.r + target.r, 255 ) ),
                    static_cast<uint8_t>( std::min<int>( base.g + target.g, 255 ) ),
                    static_cast<uint8_t>( std::min<int>( base.b + target.b, 255 ) ),
                    base.a };
                break;
            }
            case tint_blend_mode::subtract: {
                col = RGBColor{
                    static_cast<uint8_t>( std::max<int>( base.r - ( 255 - target.r ), 0 ) ),
                    static_cast<uint8_t>( std::max<int>( base.g - ( 255 - target.g ), 0 ) ),
                    static_cast<uint8_t>( std::max<int>( base.b - ( 255 - target.b ), 0 ) ),
                    base.a};
                break;
            }
            case tint_blend_mode::multiply: {
                col = RGBColor{
                    static_cast<uint8_t>( base.r *target.r / 256 ),
                    static_cast<uint8_t>( base.g *target.g / 256 ),
                    static_cast<uint8_t>( base.b *target.b / 256 ),
                    base.a};
                break;
            }
            case tint_blend_mode::normal: {
                // A truely accurate normal blend would use the alpha from the target, but that'd be
                // useless here.
                col = RGBColor{
                    static_cast<uint8_t>( ilerp<uint16_t, uint8_t>( base.r, target.r, target.a ) ),
                    static_cast<uint8_t>( ilerp<uint16_t, uint8_t>( base.g, target.g, target.a ) ),
                    static_cast<uint8_t>( ilerp<uint16_t, uint8_t>( base.b, target.b, target.a ) ),
                    base.a};
                break;
            }
            case tint_blend_mode::divide: {
                col = RGBColor{ static_cast<uint8_t>( base.r / std::max<uint8_t>( 1, target.r ) ),
                                static_cast<uint8_t>( base.g / std::max<uint8_t>( 1, target.g ) ),
                                static_cast<uint8_t>( base.b / std::max<uint8_t>( 1, target.b ) ), base.a };
                break;
            }
            case tint_blend_mode::screen: {
                auto screen_channel = []( const uint8_t base, const uint8_t blend ) -> uint8_t {
                    int result = std::clamp<int>( 255 - ( 255 - base ) * ( 255 - blend ) / 128, 0, 255 );
                    return std::clamp<int>( result, 0, 255 );
                };
                col = SDL_Color{
                    screen_channel( base.r, target.r ),
                    screen_channel( base.g, target.g ),
                    screen_channel( base.b, target.b ),
                    base.a
                };
                break;
            }
            case tint_blend_mode::softlight: {
                auto softlight_channel = []( const uint8_t base, const uint8_t blend ) -> uint8_t {
                    // Pegtop soft light formula
                    int result = ( ( 255 - 2 * blend ) * base *base / 256 + 2 * blend * base ) / 256;
                    return std::clamp<int>( result, 0, 255 );
                };
                col = SDL_Color{
                    softlight_channel( base.r, target.r ),
                    softlight_channel( base.g, target.g ),
                    softlight_channel( base.b, target.b ),
                    base.a
                };
                break;
            }
            case tint_blend_mode::hardlight: {
                auto hardlight_channel = []( const uint8_t base, const uint8_t blend ) -> uint8_t {
                    if( blend > 127 )
                    {
                        return static_cast<uint8_t>( std::clamp<int>( 255 - ( 255 - blend ) * ( ( std::max( 255 - base,
                                                     1 ) ) * 255 / 127 ) / 255, 0, 255 ) );
                    } else
                    {
                        return static_cast<uint8_t>( std::clamp<int>( blend * ( base * 255 / 127 ) / 255, 0, 255 ) );
                    }
                };
                col = SDL_Color{
                    hardlight_channel( base.r, target.r ),
                    hardlight_channel( base.g, target.g ),
                    hardlight_channel( base.b, target.b ),
                    base.a
                };
                break;
            }
            case tint_blend_mode::overlay: {
                auto overlay_channel = []( const uint8_t base, const uint8_t blend ) -> uint8_t {
                    if( base > 127 )
                    {
                        return static_cast<uint8_t>( std::clamp<int>( 255 - ( std::max( 255 - blend,
                                                     1 ) ) * ( ( 255 - base ) * 255 / 127 ) / 255, 0, 255 ) );
                    } else
                    {
                        return static_cast<uint8_t>( std::clamp<int>( blend * ( base * 255 / 127 ) / 255, 0, 255 ) );
                    }
                };
                col = SDL_Color{
                    overlay_channel( base.r, target.r ),
                    overlay_channel( base.g, target.g ),
                    overlay_channel( base.b, target.b ),
                    base.a
                };
                break;
            }
            default:
            case tint_blend_mode::tint: {
                auto base_hsv = rgb2hsv( base );
                auto dest_hsv = rgb2hsv( target );

                constexpr auto overlay = []( const uint8_t base, const uint8_t blend ) -> uint8_t {
                    if( base > 127 )
                    {
                        return static_cast<uint8_t>( std::clamp<int>( 255 - ( std::max( 255 - blend,
                                                     1 ) ) * ( ( 255 - base ) * 255 / 127 ) / 255, 0, 255 ) );
                    } else
                    {
                        return static_cast<uint8_t>( std::clamp<int>( blend * ( base * 255 / 127 ) / 255, 0, 255 ) );
                    }
                };

                base_hsv.H = dest_hsv.H;
                base_hsv.S = ilerp<uint16_t, uint8_t>( std::min( base_hsv.S, dest_hsv.S ), dest_hsv.S,
                                                       mask.has_value() ? mask.value().g : 127 );
                base_hsv.V = ilerp<uint16_t, uint8_t>( base_hsv.V, overlay( base_hsv.V, dest_hsv.V ),
                                                       mask.has_value() ? mask.value().b : 127 );

                col = hsv2rgb( base_hsv );
                break;
            }
        }
        if( mask.has_value() )
        {
            col.r = ilerp( base.r, col.r, mask.value().r );
            col.g = ilerp( base.g, col.g, mask.value().r );
            col.b = ilerp( base.b, col.b, mask.value().r );
        }
        return col;
    };

    auto postprocess = [&tint]( SDL_Color c ) -> SDL_Color {
        auto [h, s, v, a] = rgb2hsv( c );
        if( fabs( tint.contrast - 1.0f ) > 0.001f )
        {
            const float adjusted = ( ( static_cast<float>( v ) - 128.0f ) * tint.contrast ) + 128.0f;
            v =  static_cast<uint8_t>( std::clamp( adjusted, 0.0f, 255.0f ) );
        }
        if( fabs( tint.saturation - 1.0f ) > 0.001f )
        {
            s = static_cast<uint16_t>( std::clamp( static_cast<float>( s ) * tint.saturation, 0.0f,
                                                   65535.0f ) );
        }
        if( fabs( tint.brightness - 1.0f ) > 0.001f )
        {
            v = static_cast<uint8_t>( std::clamp( static_cast<float>( v ) * tint.brightness, 0.0f,
                                                  255.0f ) );
        }
        return hsv2rgb( HSVColor{ h, s, v, a } );
    };

    if( use_mask ) {
        auto effect_mask = [&]( const SDL_Color & base_rgb, const SDL_Color & mask_rgb )  -> SDL_Color {
            RGBColor res = blend_op( base_rgb, tint.color, mask_rgb );
            return postprocess( res );
        };
        apply_blend_filter(
            staging, dstRect,
            staging, srcRect,
            staging, maskRect,
            effect_mask
        );
    } else {
        auto effect_no_mask = [&]( const SDL_Color & c )  -> SDL_Color {
            RGBColor res = blend_op( c, tint.color );
            return postprocess( res );
        };
        apply_color_filter(
            staging, dstRect,
            staging, srcRect,
            effect_no_mask
        );
    }
}

texture_result tileset::get_or_default( const int sprite_index,
                                        const int mask_index,
                                        const tileset_fx_type &type,
                                        const tint_config &tint,
                                        const size_t warp_hash,
                                        const point sprite_offset ) const
{
    ZoneScoped;

#if defined(DYNAMIC_ATLAS)

    const auto base_tex_key = tileset_lookup_key{ sprite_index, TILESET_NO_MASK, tileset_fx_type::none, TILESET_NO_COLOR, TILESET_NO_WARP, point_zero };
    const auto mask_tex_key = tileset_lookup_key{ mask_index, TILESET_NO_MASK, tileset_fx_type::none, TILESET_NO_COLOR, TILESET_NO_WARP, point_zero };
    const auto mod_tex_key = tileset_lookup_key{ sprite_index, mask_index, type, tint, warp_hash, sprite_offset };

    if( g->display_overlay_state( ACTION_DISPLAY_TILES_NO_VFX ) ) {
        const auto base_tex_it = tile_lookup.find( base_tex_key );
        if( base_tex_it == tile_lookup.end() ) {
            return { nullptr, point_zero };
        }
        return { &base_tex_it->second.tex, base_tex_it->second.warp_offset };
    }

    const auto mod_tex_it = tile_lookup.find( mod_tex_key );
    if( mod_tex_it != tile_lookup.end() ) {
        return { &mod_tex_it->second.tex, mod_tex_it->second.warp_offset };
    }

    const auto base_tex_it = tile_lookup.find( base_tex_key );
    if( base_tex_it == tile_lookup.end() ) {
        return { nullptr, point_zero };
    }

    const auto mask_tex_it = tile_lookup.find( mask_tex_key );

    const color_pixel_function_pointer vfx_func = get_pixel_function( type );
    if( !vfx_func ) {
        debugmsg( "Error loading visual effect function" );
    }

    {
        ZoneScoped;

        const texture &base_tex = base_tex_it->second.tex;
        const texture *mask_tex = ( mask_tex_it != tile_lookup.end() ) ? &mask_tex_it->second.tex : nullptr;

        const auto [spr_w, spr_h] = base_tex.dimension();

        // Calculate output bounds based on UV warp (if present)
        // The output may be larger than the sprite if the UV warp extends beyond sprite bounds
        int out_w = spr_w;
        int out_h = spr_h;
        point warp_output_offset = point_zero;  // Offset of output relative to sprite origin

        if( warp_hash != TILESET_NO_WARP ) {
            auto [warp_surf, warp_offset, offset_mode] = get_warp_surface( warp_hash );
            if( warp_surf ) {
                // Calculate the bounds of the output in sprite-local coordinates
                // We need to scan the UV surface to find where pixels actually end up
                // In offset mode, UV values can shift pixels beyond the UV modifier's physical bounds

                // Start with sprite bounds as baseline
                int min_x = 0;
                int min_y = 0;
                int max_x = spr_w;
                int max_y = spr_h;

                if( SDL_MUSTLOCK( warp_surf ) ) {
                    SDL_LockSurface( warp_surf );
                }

                // Scan UV surface to find actual output bounds
                for( int uv_y = 0; uv_y < warp_surf->h; ++uv_y ) {
                    for( int uv_x = 0; uv_x < warp_surf->w; ++uv_x ) {
                        Uint8 uv_r, uv_g, uv_b, uv_a;
                        get_pixel_rgba( warp_surf, uv_x, uv_y, uv_r, uv_g, uv_b, uv_a );

                        // Skip transparent pixels (they don't contribute to output)
                        if( uv_a == 0 ) {
                            continue;
                        }

                        // Calculate where this UV pixel renders in sprite-local coordinates
                        const int tile_rel_x = warp_offset.x + uv_x;
                        const int tile_rel_y = warp_offset.y + uv_y;
                        const int sprite_local_x = tile_rel_x - sprite_offset.x;
                        const int sprite_local_y = tile_rel_y - sprite_offset.y;

                        // Check if this pixel references a valid source pixel
                        int src_x, src_y;
                        if( offset_mode ) {
                            src_x = sprite_local_x + ( static_cast<int>( uv_r ) - 127 );
                            src_y = sprite_local_y + ( static_cast<int>( uv_g ) - 127 );
                        } else {
                            int uv_target_x = warp_surf->w > 1 ? ( uv_r * ( warp_surf->w - 1 ) + 127 ) / 255 : 0;
                            int uv_target_y = warp_surf->h > 1 ? ( ( 255 - uv_g ) * ( warp_surf->h - 1 ) + 127 ) / 255 : 0;
                            int target_rel_x = warp_offset.x + uv_target_x;
                            int target_rel_y = warp_offset.y + uv_target_y;
                            src_x = target_rel_x - sprite_offset.x;
                            src_y = target_rel_y - sprite_offset.y;
                        }

                        // If this UV pixel references a valid source, it will render at sprite_local position
                        if( src_x >= 0 && src_x < spr_w && src_y >= 0 && src_y < spr_h ) {
                            min_x = std::min( min_x, sprite_local_x );
                            min_y = std::min( min_y, sprite_local_y );
                            max_x = std::max( max_x, sprite_local_x + 1 );
                            max_y = std::max( max_y, sprite_local_y + 1 );
                        }
                    }
                }

                if( SDL_MUSTLOCK( warp_surf ) ) {
                    SDL_UnlockSurface( warp_surf );
                }

                out_w = max_x - min_x;
                out_h = max_y - min_y;
                warp_output_offset = point( min_x, min_y );
            }
        }

        // Allocate staging area for the processing pipeline
        // Row 0: [source (spr_w x spr_h)][mask (spr_w x spr_h)]
        // Row 1: [tinted (spr_w x spr_h)][vfx (spr_w x spr_h)]
        // Row 2: [warped (out_w x out_h)] - may be larger than sprite
        // Row 3: [final (out_w x out_h)]
        const int staging_w = std::max( spr_w * 2, out_w );
        const int staging_h = spr_h * 2 + out_h * 2;
        const auto [st_tex, st_surf, st_sub_rect] =
            texture_atlas()->get_staging_area( staging_w, staging_h );

        const auto st_sub_rect_source = SDL_Rect{ st_sub_rect.x + 0, st_sub_rect.y + 0, spr_w, spr_h };
        const auto st_sub_rect_mask = SDL_Rect{ st_sub_rect.x + spr_w, st_sub_rect.y + 0, spr_w, spr_h };
        const auto st_sub_rect_tinted = SDL_Rect{ st_sub_rect.x + 0, st_sub_rect.y + spr_h, spr_w, spr_h };
        const auto st_sub_rect_vfx = SDL_Rect{ st_sub_rect.x + spr_w, st_sub_rect.y + spr_h, spr_w, spr_h };
        const auto st_sub_rect_warped = SDL_Rect{ st_sub_rect.x + 0, st_sub_rect.y + spr_h * 2, out_w, out_h };
        const auto st_sub_rect_final = SDL_Rect{ st_sub_rect.x + 0, st_sub_rect.y + spr_h * 2 + out_h, out_w, out_h };

        // Copy the sprites from the atlas's CPU copy. A GPU readback waits for every queued draw.
        // Pixels a sprite does not cover stay magenta, and a mask stretches to the sprite size.
        SDL_FillSurfaceRect( st_surf, &st_sub_rect,
                             SDL_MapRGBA( SDL_GetPixelFormatDetails( st_surf->format ),
                                          nullptr, 255, 0, 255, 255 ) );
        const auto copy_sprite = [&]( const texture & tex, SDL_Rect dst ) {
            const auto [found, sheet_surf, src] = tileset_atlas->readback_find( tex );
            if( found && sheet_surf != nullptr ) {
                SDL_SetSurfaceBlendMode( sheet_surf, SDL_BLENDMODE_NONE );
                SDL_BlitSurfaceScaled( sheet_surf, &src, st_surf, &dst, SDL_SCALEMODE_NEAREST );
            }
        };
        copy_sprite( base_tex, st_sub_rect_source );
        if( mask_tex ) {
            copy_sprite( *mask_tex, st_sub_rect_mask );
        }

        if( !tint.has_value() ) {
            apply_color_filter( st_surf, st_sub_rect_tinted, st_surf, st_sub_rect_source, color_pixel_copy );
        } else {
            apply_surf_blend_effect( st_surf, tint, mask_tex, st_sub_rect_tinted,
                                     st_sub_rect_source, st_sub_rect_mask );
        }

        switch( type ) {
            case tileset_fx_type::overexposed: {
                tint_config vfx_tint;
                if( get_option<std::string>( "NIGHT_VISION_DEFAULT_COLOR" ) == "custom" ) {
                    vfx_tint = tint_config{ RGBColor::try_parse( get_option<std::string>( "NIGHT_VISION_COLOR" ) ) };
                } else {
                    vfx_tint = tint_config{ RGBColor::try_parse( get_option<std::string>( "NIGHT_VISION_DEFAULT_COLOR" ) ) };
                }
                vfx_tint.blend_mode = tint_blend_mode::tint;
                vfx_tint.brightness = 1.25f;
                apply_surf_blend_effect( st_surf, vfx_tint, false, st_sub_rect_vfx, st_sub_rect_tinted, {} );
                break;
            }
            case tileset_fx_type::night: {
                tint_config vfx_tint;
                if( get_option<std::string>( "NIGHT_VISION_DEFAULT_COLOR" ) == "custom" ) {
                    vfx_tint = tint_config{ RGBColor::try_parse( get_option<std::string>( "NIGHT_VISION_COLOR" ) ) };
                } else {
                    vfx_tint = tint_config{ RGBColor::try_parse( get_option<std::string>( "NIGHT_VISION_DEFAULT_COLOR" ) ) };
                }
                vfx_tint.blend_mode = tint_blend_mode::tint;
                vfx_tint.brightness = 0.75f;
                apply_surf_blend_effect( st_surf, vfx_tint, false, st_sub_rect_vfx, st_sub_rect_tinted, {} );
                break;
            }
            case tileset_fx_type::enhanced_overexposed: {
                tint_config vfx_tint;
                if( get_option<std::string>( "ENHANCED_NIGHT_VISION_DEFAULT_COLOR" ) == "custom" ) {
                    vfx_tint = tint_config{ RGBColor::try_parse( get_option<std::string>( "ENHANCED_NIGHT_VISION_COLOR" ) ) };
                } else {
                    vfx_tint = tint_config{ RGBColor::try_parse( get_option<std::string>( "ENHANCED_NIGHT_VISION_DEFAULT_COLOR" ) ) };
                }
                vfx_tint.blend_mode = tint_blend_mode::tint;
                vfx_tint.brightness = 1.25f;
                apply_surf_blend_effect( st_surf, vfx_tint, false, st_sub_rect_vfx, st_sub_rect_tinted, {} );
                break;
            }
            case tileset_fx_type::enhanced_night: {
                tint_config vfx_tint;
                if( get_option<std::string>( "ENHANCED_NIGHT_VISION_DEFAULT_COLOR" ) == "custom" ) {
                    vfx_tint = tint_config{ RGBColor::try_parse( get_option<std::string>( "ENHANCED_NIGHT_VISION_COLOR" ) ) };
                } else {
                    vfx_tint = tint_config{ RGBColor::try_parse( get_option<std::string>( "ENHANCED_NIGHT_VISION_DEFAULT_COLOR" ) ) };
                }
                vfx_tint.blend_mode = tint_blend_mode::tint;
                vfx_tint.brightness = 0.75f;
                apply_surf_blend_effect( st_surf, vfx_tint, false, st_sub_rect_vfx, st_sub_rect_tinted, {} );
                break;
            }
            default: {
                apply_color_filter( st_surf, st_sub_rect_vfx, st_surf, st_sub_rect_tinted, vfx_func );
                break;
            }
        }

        // Apply UV warp if specified
        SDL_Rect final_src_rect = st_sub_rect_vfx;
        int final_w = spr_w;
        int final_h = spr_h;
        if( warp_hash != TILESET_NO_WARP ) {
            auto [warp_surf, warp_offset, offset_mode] = get_warp_surface( warp_hash );
            if( warp_surf ) {
                // Apply UV remapping from vfx result to warped slot
                // Pass the warp_output_offset so apply_uv_remap knows where to place pixels
                apply_uv_remap( st_surf, st_sub_rect_warped,
                                st_surf, st_sub_rect_vfx,
                                warp_surf, warp_offset, offset_mode,
                                sprite_offset, warp_output_offset,
                                tile_width, tile_height,
                                nullptr );  // color function already applied
                final_src_rect = st_sub_rect_warped;
                final_w = out_w;
                final_h = out_h;
            }
        }

        // Copy final result to the final slot (clean blit for atlas storage)
        apply_color_filter( st_surf, st_sub_rect_final, st_surf, final_src_rect, color_pixel_copy );

        auto surf_hash = get_surface_hash( st_surf, &st_sub_rect_final );

        const auto atl_tex = tileset_atlas->get_or_create_sprite(
        final_w, final_h, surf_hash, [&]( SDL_Surface * dstSurf, const SDL_Rect * dstRect ) {
            const SDL_Rect
            srcRect{( st_sub_rect_final.x ), ( st_sub_rect_final.y ), ( st_sub_rect_final.w ),
                    ( st_sub_rect_final.h )};
            SDL_BlitSurface( st_surf, &srcRect, dstSurf, dstRect );
        } );

        auto &[at_tex, at_rect] = atl_tex;
        auto [entry, ok] = tile_lookup.emplace( mod_tex_key,
                                                tile_lookup_entry{ texture( std::move( at_tex ), at_rect ), warp_output_offset } );
        if( !ok ) {
            dbg( DL::Error ) << "dynamic atlas hash collision, you will likely see minor graphical issues" <<
                             std::endl;
        }
        return { &entry->second.tex, entry->second.warp_offset };
    }
#else
    if( sprite_index >= tile_values.size() ) {
        return { nullptr, point_zero };
    }

    switch( type ) {
        case tileset_fx_type::shadow:
            return { &shadow_tile_values[sprite_index], point_zero };
        case tileset_fx_type::night:
            return { &night_tile_values[sprite_index], point_zero };
        case tileset_fx_type::overexposed:
            return { &overexposed_tile_values[sprite_index], point_zero };
        case tileset_fx_type::underwater:
            return { &underwater_tile_values[sprite_index], point_zero };
        case tileset_fx_type::underwater_dark:
            return { &underwater_dark_tile_values[sprite_index], point_zero };
        case tileset_fx_type::memory:
            return { &memory_tile_values[sprite_index], point_zero };
        case tileset_fx_type::z_overlay:
            return { &z_overlay_values[sprite_index], point_zero };
        default:
            return { &tile_values[sprite_index], point_zero };
    }
#endif
}

#if defined(DYNAMIC_ATLAS)
std::tuple<bool, SDL_Surface *, SDL_Rect> tileset::get_sprite_surface( int sprite_index ) const
{
    const auto base_tex_key = tileset_lookup_key{
        sprite_index, TILESET_NO_MASK, tileset_fx_type::none, TILESET_NO_COLOR, TILESET_NO_WARP, point_zero
    };

    const auto tex_it = tile_lookup.find( base_tex_key );
    if( tex_it == tile_lookup.end() ) {
        return std::make_tuple( false, nullptr, SDL_Rect{} );
    }

    return tileset_atlas->readback_find( tex_it->second.tex );
}

size_t tileset::register_warp_surface( SDL_Surface_Ptr surface, const point offset,
                                       const bool offset_mode ) const
{
    // Compute hash of the surface content
    const size_t hash = get_surface_hash( surface.get(), nullptr );
    if( hash == TILESET_NO_WARP ) {
        // Extremely unlikely, but avoid collision with "no warp" sentinel
        // Just use the surface anyway with a modified hash
        warp_cache[1] = warp_cache_entry{ std::move( surface ), offset, offset_mode };
        return 1;
    }
    // Only store if not already cached (same UV state = same hash)
    if( warp_cache.find( hash ) == warp_cache.end() ) {
        warp_cache[hash] = warp_cache_entry{ std::move( surface ), offset, offset_mode };
    }
    return hash;
}

std::tuple<SDL_Surface *, point, bool> tileset::get_warp_surface( const size_t warp_hash ) const
{
    const auto it = warp_cache.find( warp_hash );
    if( it == warp_cache.end() ) {
        return std::make_tuple( nullptr, point_zero, true );
    }
    const auto &entry = it->second;
    return std::make_tuple( entry.surface.get(), entry.offset, entry.offset_mode );
}

void tileset::clear_warp_cache() const
{
    warp_cache.clear();
}
#endif

bool tileset_loader::create_textures_from_tile_atlas( const SDL_Surface_Ptr &tile_atlas,
        point offset )
{
    assert( tile_atlas );

#if defined(DYNAMIC_ATLAS)
    return copy_surface_to_dynamic_atlas( tile_atlas, offset );
#else

    /** perform color filter conversion here */
    using tiles_pixel_color_entry = std::tuple<std::vector<texture>*, std::string>;
    std::array<tiles_pixel_color_entry, 8> tile_values_data = {{
            { std::make_tuple( &ts.tile_values, "color_pixel_none" ) },
            { std::make_tuple( &ts.shadow_tile_values, "color_pixel_grayscale" ) },
            { std::make_tuple( &ts.night_tile_values, "color_pixel_nightvision" ) },
            { std::make_tuple( &ts.overexposed_tile_values, "color_pixel_overexposed" ) },
            { std::make_tuple( &ts.underwater_tile_values, "color_pixel_underwater" ) },
            { std::make_tuple( &ts.underwater_dark_tile_values, "color_pixel_underwater_dark" ) },
            { std::make_tuple( &ts.z_overlay_values, "color_pixel_zoverlay" ) },
            { std::make_tuple( &ts.memory_tile_values, tilecontext->memory_map_mode ) }
        }
    };
    for( tiles_pixel_color_entry &entry : tile_values_data ) {
        std::vector<texture> *tile_values = std::get<0>( entry );
        color_pixel_function_pointer color_pixel_function = get_color_pixel_function( std::get<1>
                ( entry ) );
        bool success;
        if( !color_pixel_function ) {
            // TODO: Move it inside apply_color_filter.
            success = copy_surface_to_texture( tile_atlas, offset, *tile_values );
        } else {
            success = copy_surface_to_texture( apply_color_filter_blit_copy( tile_atlas, color_pixel_function ),
                                               offset,
                                               *tile_values );
        }
        if( !success ) {
            return false;
        }
    }
    return true;
#endif
}

template<typename T>
static void extend_vector_by( std::vector<T> &vec, const size_t additional_size )
{
    vec.resize( vec.size() + additional_size );
}

namespace
{

/// Tilesheet images being decoded on worker threads ahead of their use, by path.
/// Lock `mutex` for every access, so that a tileset can load on a pool worker.
struct pending_image_map {
    std::mutex mutex;
    std::unordered_map<std::string, std::shared_ptr<claimable_task<SDL_Surface_Ptr>>> images;
};

auto pending_images() -> pending_image_map & // *NOPAD*
{
    static auto images = pending_image_map{};
    return images;
}

/// Starts decoding the images at `paths` on worker threads, for @ref take_image to pick up.
/// Decoding is a large part of loading a tileset and does not need the main thread.
auto decode_images_ahead( const std::vector<std::string> &paths ) -> void
{
    auto &pending = pending_images();
    const auto lock = std::scoped_lock( pending.mutex );
    for( const auto &path : paths ) {
        if( !pending.images.contains( path ) ) {
            pending.images[path] = get_thread_pool().submit_claimable( [path]() {
                return load_image( path.c_str() );
            } );
        }
    }
}

/// Paths of the tilesheet images that the "tiles-new" entries of a tile config refer to.
auto tilesheet_image_paths( const JsonObject &config,
                            const std::string &tileset_root ) -> std::vector<std::string>
{
    auto paths = std::vector<std::string> {};
    for( const JsonObject &tile_part_def : config.get_array( "tiles-new" ) ) {
        tile_part_def.allow_omitted_members();
        auto path = tileset_root + '/' + tile_part_def.get_string( "file" );
        if( file_exist( path ) ) {
            paths.push_back( std::move( path ) );
        }
    }
    return paths;
}

/// The decoded image at `path`, either from @ref decode_images_ahead or decoded right now.
/// A pending image that no worker has started yet is decoded right now, so the caller does
/// not wait behind other tasks of the pool.
auto take_image( const std::string &path ) -> SDL_Surface_Ptr
{
    const auto extract_pending = [&path]() {
        const auto lock = std::scoped_lock( pending_images().mutex );
        return pending_images().images.extract( path );
    };
    if( auto pending = extract_pending() ) {
        return pending.mapped()->take();
    }
    return load_image( path.c_str() );
}

} // namespace

void tileset_loader::load_tileset( const std::string &img_path, const bool pump_events )
{
    const SDL_Surface_Ptr tile_atlas = take_image( img_path );
    assert( tile_atlas );
    tile_atlas_width = tile_atlas->w;

    if( R >= 0 && R <= 255 && G >= 0 && G <= 255 && B >= 0 && B <= 255 ) {
        const Uint32 key = SDL_MapRGB( SDL_GetPixelFormatDetails( tile_atlas->format ), nullptr, 0, 0, 0 );
        throwErrorIf( !SDL_SetSurfaceColorKey( tile_atlas.get(), true, key ),
                      "SDL_SetSurfaceColorKey failed" );
        throwErrorIf( !SDL_SetSurfaceRLE( tile_atlas.get(), true ), "SDL_SetSurfaceRLE failed" );
    }

    const bool is_software_renderer =
        ( std::string_view( SDL_GetRendererName( renderer.get() ) ) == "software" );
    // Software rendering stores textures as surfaces with run-length encoding, which makes extracting a part
    // in the middle of the texture slow. Therefore this "simulates" that the renderer only supports one tile
    // per texture. Each tile will go on its own texture object.
    int max_texture_width;
    int max_texture_height;
    if( is_software_renderer ) {
        max_texture_width = sprite_width;
        max_texture_height = sprite_height;
    } else {
        const auto props = SDL_GetRendererProperties( renderer.get() );
        const int max_tex = static_cast<int>(
                                SDL_GetNumberProperty( props, SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0 ) );
        max_texture_width = max_tex;
        max_texture_height = max_tex;
    }
    // for debugging only: force a very small maximal texture size, as to trigger
    // splitting the tile atlas.
#if 0
    // +1 to check correct rounding
    max_texture_width = sprite_width * 10 + 1;
    max_texture_height = sprite_height * 20 + 1;
#endif

    const int min_tile_xcount = 128;
    const int min_tile_ycount = min_tile_xcount * 2;

    if( max_texture_width == 0 ) {
        max_texture_width = sprite_width * min_tile_xcount;
        dbg( DL::Info ) <<
                        "max_texture_width was set to 0.  Changing it to " <<
                        max_texture_width;
    } else {
        throwErrorIf( max_texture_width < sprite_width,
                      "Maximal texture width is smaller than tile width" );
    }

    if( max_texture_height == 0 ) {
        max_texture_height = sprite_height * min_tile_ycount;
        dbg( DL::Info ) <<
                        "max_texture_height was set to 0.  Changing it to "
                        << max_texture_height;
    } else {
        throwErrorIf( max_texture_height < sprite_height,
                      "Maximal texture height is smaller than tile height" );
    }

    // Number of tiles in each dimension that fits into a (maximal) SDL texture.
    // If the tile atlas contains more than that, we have to split it.
    const int max_tile_xcount = max_texture_width / sprite_width;
    const int max_tile_ycount = max_texture_height / sprite_height;
    // Range over the tile atlas, wherein each rectangle fits into the maximal
    // SDL texture size. In other words: a range over the parts into which the
    // tile atlas needs to be split.
    const rect_range<SDL_Rect> output_range(
        max_tile_xcount * sprite_width,
        max_tile_ycount * sprite_height,
        point( divide_round_up( tile_atlas->w, max_texture_width ), divide_round_up( tile_atlas->h,
                max_texture_height ) ) );

    const int expected_tilecount = ( tile_atlas->w / sprite_width ) * ( tile_atlas->h / sprite_height );

#if !defined(DYNAMIC_ATLAS)
    extend_vector_by( ts.tile_values, expected_tilecount );
    extend_vector_by( ts.shadow_tile_values, expected_tilecount );
    extend_vector_by( ts.night_tile_values, expected_tilecount );
    extend_vector_by( ts.overexposed_tile_values, expected_tilecount );
    extend_vector_by( ts.underwater_tile_values, expected_tilecount );
    extend_vector_by( ts.underwater_dark_tile_values, expected_tilecount );
    extend_vector_by( ts.z_overlay_values, expected_tilecount );
    extend_vector_by( ts.memory_tile_values, expected_tilecount );
#endif

    for( const SDL_Rect sub_rect : output_range ) {
        assert( sub_rect.x % sprite_width == 0 );
        assert( sub_rect.y % sprite_height == 0 );
        assert( sub_rect.w % sprite_width == 0 );
        assert( sub_rect.h % sprite_height == 0 );
        SDL_Surface_Ptr smaller_surf;

        if( is_contained( SDL_Rect{ 0, 0, tile_atlas->w, tile_atlas->h }, sub_rect ) ) {
            // can use tile_atlas directly, it is completely contained in the output rectangle
        } else {
            // Need a temporary surface that contains the parts of the tile atlas that fit
            // into sub_rect. But doesn't always need to be as large as sub_rect.
            const int w = std::min( tile_atlas->w - sub_rect.x, sub_rect.w );
            const int h = std::min( tile_atlas->h - sub_rect.y, sub_rect.h );
            smaller_surf = ::create_surface_32( w, h );
            assert( smaller_surf );
            const SDL_Rect inp{ sub_rect.x, sub_rect.y, w, h };
            throwErrorIf( !SDL_BlitSurface( tile_atlas.get(), &inp, smaller_surf.get(), nullptr ),
                          "SDL_BlitSurface failed" );
        }
        const SDL_Surface_Ptr &surf_to_use = smaller_surf ? smaller_surf : tile_atlas;
        assert( surf_to_use );

        if( !create_textures_from_tile_atlas( surf_to_use, point( sub_rect.x, sub_rect.y ) ) ) {
            // May happen on some systems - there's nothing we can do about it
            throw std::runtime_error(
                _(
                    "Failed to create texture atlas, see debug.log for details.  "
                    "This commonly happens if the device is low on memory.  "
                    "Try rebooting device, or using another tileset or a different renderer."
                )
            );
        }

        if( pump_events ) {
            inp_mngr.pump_events();
        }
    }

    size = expected_tilecount;
}

void cata_tiles::set_draw_scale( float scale )
{
    assert( tileset_ptr );
    tile_width = tileset_ptr->get_tile_width() * tileset_ptr->get_tile_pixelscale() * scale / 16;
    tile_height = tileset_ptr->get_tile_height() * tileset_ptr->get_tile_pixelscale() * scale / 16;

    tile_ratiox = ( static_cast<float>( tile_width ) / static_cast<float>( fontwidth ) );
    tile_ratioy = ( static_cast<float>( tile_height ) / static_cast<float>( fontheight ) );
}

std::optional<tile_search_result> cata_tiles::tile_type_search( const tile_search_params &tile )
{
    ZoneScoped;
    auto [id, category, subcategory, subtile, rota] = tile;
    std::optional<tile_lookup_res> res = find_tile_looks_like( id, category );
    const tile_type *tt = nullptr;
    if( res ) {
        tt = &( res->tile() );
    }
    const std::string &found_id = res ? ( res->id() ) : id;

    if( !tt ) {
        uint32_t sym = UNKNOWN_UNICODE;
        nc_color col = c_white;
        if( category == C_FURNITURE ) {
            const furn_str_id fid( found_id );
            if( fid.is_valid() ) {
                const furn_t &f = fid.obj();
                sym = f.symbol();
                col = f.color();
            }
        } else if( category == C_TERRAIN ) {
            const ter_str_id tid( found_id );
            if( tid.is_valid() ) {
                const ter_t &t = tid.obj();
                sym = t.symbol();
                col = t.color();
            }
        } else if( category == C_MONSTER ) {
            const mtype_id mid( found_id );
            if( mid.is_valid() ) {
                const mtype &mt = mid.obj();
                sym = UTF8_getch( mt.sym );
                col = mt.color;
            }
        } else if( category == C_VEHICLE_PART ) {
            const vpart_id vpid( found_id.substr( 3 ) );
            if( vpid.is_valid() ) {
                const vpart_info &v = vpid.obj();

                if( subtile == open_ ) {
                    sym = '\'';
                } else if( subtile == broken ) {
                    sym = v.sym_broken;
                } else {
                    sym = v.sym;
                }
                subtile = -1;

                tileray face = tileray( units::from_degrees( rota ) );
                sym = special_symbol( face.dir_symbol( sym ) );
                rota = 0;

                col = v.color;
            }
        } else if( category == C_FIELD ) {
            const field_type_id fid = field_type_id( found_id );
            sym = fid.obj().get_codepoint();
            // TODO: field intensity?
            col = fid.obj().get_color();
        } else if( category == C_TRAP ) {
            const trap_str_id tmp( found_id );
            if( tmp.is_valid() ) {
                const trap &t = tmp.obj();
                sym = t.sym;
                col = t.color;
            }
        } else if( category == C_ITEM ) {
            //TODO!: push this up, it's a bad one
            item *tmp;
            if( found_id.starts_with( "corpse_" ) ) {
                tmp = item::spawn_temporary( itype_corpse, calendar::start_of_cataclysm );
            } else {
                tmp = item::spawn_temporary( found_id, calendar::start_of_cataclysm );
            }
            sym = tmp->symbol().empty() ? ' ' : tmp->symbol().front();
            col = tmp->color();
        } else if( category == C_OVERMAP_TERRAIN ) {
            const oter_type_str_id tmp( id );
            if( tmp.is_valid() ) {
                sym = tmp->symbol;
                col = tmp->color;
            }
        } else if( category == C_OVERMAP_WEATHER ) {
            const weather_type_id weather_type_id( id );
            if( weather_type_id.is_valid() ) {
                sym = weather_type_id->symbol;
                col = weather_type_id->color;
            }
        } else if( category == C_OVERMAP_NOTE ) {
            sym = id[5];
            col = color_from_string( id.substr( 7, id.length() - 1 ) );
        } else if( category == C_BULLET ) {
            static const auto default_bullet = std::string{ "animation_bullet_normal_0deg" };
            auto res = find_tile_with_season( default_bullet );
            if( res ) {
                return tile_search_result{ .tt = &res->tile(), .found_id = res->id() };
            }
        }
        // Special cases for walls
        switch( sym ) {
            case LINE_XOXO:
            case LINE_XOXO_UNICODE:
                sym = LINE_XOXO_C;
                break;
            case LINE_OXOX:
            case LINE_OXOX_UNICODE:
                sym = LINE_OXOX_C;
                break;
            case LINE_XXOO:
            case LINE_XXOO_UNICODE:
                sym = LINE_XXOO_C;
                break;
            case LINE_OXXO:
            case LINE_OXXO_UNICODE:
                sym = LINE_OXXO_C;
                break;
            case LINE_OOXX:
            case LINE_OOXX_UNICODE:
                sym = LINE_OOXX_C;
                break;
            case LINE_XOOX:
            case LINE_XOOX_UNICODE:
                sym = LINE_XOOX_C;
                break;
            case LINE_XXXO:
            case LINE_XXXO_UNICODE:
                sym = LINE_XXXO_C;
                break;
            case LINE_XXOX:
            case LINE_XXOX_UNICODE:
                sym = LINE_XXOX_C;
                break;
            case LINE_XOXX:
            case LINE_XOXX_UNICODE:
                sym = LINE_XOXX_C;
                break;
            case LINE_OXXX:
            case LINE_OXXX_UNICODE:
                sym = LINE_OXXX_C;
                break;
            case LINE_XXXX:
            case LINE_XXXX_UNICODE:
                sym = LINE_XXXX_C;
                break;
            default:
                // sym goes unchanged
                break;
        }

        if( sym != 0 && sym < 256 ) {
            // see cursesport.cpp, function wattron
            const int pairNumber = col.to_color_pair_index();
            const cata_cursesport::pairs &colorpair = cata_cursesport::colorpairs[pairNumber];
            // What about isBlink?
            const bool isBold = col.is_bold();
            const int FG = colorpair.FG + ( isBold ? 8 : 0 );
            std::string generic_id = get_ascii_tile_id( sym, FG, -1 );

            // do not rotate fallback tiles!
            if( sym != LINE_XOXO_C && sym != LINE_OXOX_C ) {
                rota = 0;
            }
            if( tileset_ptr->find_tile_type( generic_id ) ) {
                return tile_type_search( {generic_id, C_NONE, subcategory, subtile, rota} );
            }
            // Try again without color this time (using default color).
            generic_id = get_ascii_tile_id( sym, -1, -1 );
            if( tileset_ptr->find_tile_type( generic_id ) ) {
                return tile_type_search( {generic_id, C_NONE, subcategory, subtile, rota} );
            }
        }
    }

    // if id is not found, try to find a tile for the category+subcategory combination
    if( !tt ) {
        const std::string &category_id = TILE_CATEGORY_IDS[category];
        if( !category_id.empty() && !subcategory.empty() ) {
            tt = tileset_ptr->find_tile_type( "unknown_" + category_id + "_" + subcategory );
        }
    }

    // if at this point we have no tile, try just the category
    if( !tt ) {
        const std::string &category_id = TILE_CATEGORY_IDS[category];
        if( !category_id.empty() ) {
            tt = tileset_ptr->find_tile_type( "unknown_" + category_id );
        }
    }

    // if we still have no tile, we're out of luck, fall back to unknown
    if( !tt ) {
        tt = tileset_ptr->find_tile_type( "unknown" );
    }

    //  this really shouldn't happen, but the tileset creator might have forgotten to define an unknown tile
    if( !tt ) {
        return std::nullopt;
    }

    return std::optional{tile_search_result{tt, found_id}};
}

void tileset_loader::load( const std::string &tileset_id, const bool precheck,
                           const bool pump_events )
{
    load_base( { .tileset_id = tileset_id, .precheck = precheck, .pump_events = pump_events } );
    if( !precheck ) {
        finish_load( pump_events );
    }
}

auto tileset_loader::load_base( const base_options &opts ) -> void
{
    const auto &[tileset_id, precheck, pump_events] = opts;
    std::string json_conf;
    std::string tileset_path;
    std::string tileset_root;

    const auto tset_iter = TILESETS.find( tileset_id );
    if( tset_iter != TILESETS.end() ) {
        tileset_root = tset_iter->second;
        dbg( DL::Info ) << '"' << tileset_id << '"' << " tileset: found config file path: " << tileset_root;
        get_tile_information( tileset_root + '/' + PATH_INFO::tileset_conf(),
                              json_conf, tileset_path );
        dbg( DL::Info ) << "Current tileset is: " << tileset_id;
    } else {
        dbg( DL::Error ) << "Tileset \"" << tileset_id << "\" from options is invalid";
        json_conf = PATH_INFO::defaulttilejson();
        tileset_path = PATH_INFO::defaulttilepng();
    }

    std::string json_path = tileset_root + '/' + json_conf;
    base_img_path = tileset_root + '/' + tileset_path;

    dbg( DL::Info ) << "Attempting to Load JSON file " << json_path;
    if( !file_exist( json_path ) ) {
        throw std::runtime_error( std::string( "Failed to open tile info json: " ) + json_path );
    }
    // Tile configs are big; reading from memory lets the JSON parser scan them directly.
    memory_istream config_file( read_entire_file( json_path ) );

    JsonIn config_json( config_file );
    JsonObject config = config_json.get_object();

    // "tile_info" section must exist.
    if( !config.has_member( "tile_info" ) ) {
        config.throw_error( "\"tile_info\" missing" );
    }

    for( const JsonObject &curr_info : config.get_array( "tile_info" ) ) {
        ts.tile_height = curr_info.get_int( "height" );
        ts.tile_width = curr_info.get_int( "width" );
        ts.zlevel_height = curr_info.get_int( "zlevel_height", 0 );
        ts.zlevel_height = 0;
        ts.iso = curr_info.get_bool( "iso", false );
        ts.tile_pixelscale = curr_info.get_float( "pixelscale", 1.0f );
        ts.prevent_occlusion_min_dist = curr_info.get_float( "retract_dist_min", -1.0f );
        ts.prevent_occlusion_min_dist = -1.0f;
        ts.prevent_occlusion_max_dist = curr_info.get_float( "retract_dist_max", 0.0f );
        ts.prevent_occlusion_max_dist = 0.0f;
    }

    if( precheck ) {
        config.allow_omitted_members();
        return;
    }
    ts.tileset_id = tileset_id;
#if defined(DYNAMIC_ATLAS)
    ts.tileset_atlas = std::make_unique<dynamic_atlas>( 4096, 4096, ts.tile_width, ts.tile_height );
    ts.tileset_atlas->start_batch();
#endif
    // Load tile information if available.
    offset = 0;
    load_internal( config, tileset_root, base_img_path, pump_events );
}

auto tileset_loader::finish_load( const bool pump_events ) -> void
{
    // Load mod tilesets if available
    for( const mod_tileset &mts : all_mod_tilesets ) {
        // Set sprite_id offset to separate from other tilesets.
        sprite_id_offset = offset;
        const auto &tileset_root = mts.get_base_path();
        const auto &json_path = mts.get_full_path();

        if( !mts.is_compatible( ts.tileset_id ) ) {
            dbg( DL::Info ) << "Mod tileset in \"" << json_path << "\" is not compatible.";
            continue;
        }
        dbg( DL::Info ) << "Attempting to Load JSON file " << json_path;
        if( !file_exist( json_path ) ) {
            throw std::runtime_error( std::string( "Failed to open tile info json: " ) + json_path );
        }
        memory_istream mod_config_file( read_entire_file( json_path ) );

        JsonIn mod_config_json( mod_config_file );

        const auto mark_visited = []( const JsonObject & jobj ) {
            // These fields have been visited in load_mod_tileset
            jobj.get_string_array( "compatibility" );
        };

        int num_in_file = 1;
        if( mod_config_json.test_array() ) {
            for( const JsonObject &mod_config : mod_config_json.get_array() ) {
                if( mod_config.get_string( "type" ) == "mod_tileset" ) {
                    if( num_in_file == mts.num_in_file() ) {
                        mark_visited( mod_config );
                        load_internal( mod_config, tileset_root, base_img_path, pump_events );
                        break;
                    }
                    num_in_file++;
                }
                mod_config.allow_omitted_members();
            }
        } else {
            JsonObject mod_config = mod_config_json.get_object();
            mark_visited( mod_config );
            load_internal( mod_config, tileset_root, base_img_path, pump_events );
        }
    }
    // Parse each name once, in read order: one random color ("!name") per id of a tile entry,
    // shared by the subtiles of that id.
    auto tints = std::vector<RGBColor>();
    for( const auto &name : tint_names ) {
        const auto color = RGBColor::try_parse( name );
        if( !color ) {
            debugmsg( "Unknown color value: %s", name );
        }
        tints.push_back( color.value_or( RGBColor{} ) );
    }
    for( const auto &[tile_id, tint] : tint_of_tile ) {
        if( const auto tile = ts.tile_ids.find( tile_id ); tile != ts.tile_ids.end() ) {
            tile->second.default_tint = tints[tint];
        }
    }

    // loop through all tile ids and eliminate empty/invalid things
    for( auto it = ts.tile_ids.begin(); it != ts.tile_ids.end(); ) {
        // second is the tile_type describing that id
        auto &td = it->second;
        process_variations_after_loading( td.sprite.fg );
        process_variations_after_loading( td.sprite.bg );
        // All tiles need at least foreground or background data, otherwise they are useless.
        if( td.sprite.bg.empty() && td.sprite.fg.empty() ) {
            dbg( DL::Warn ) << "tile " << it->first << " has no (valid) foreground nor background";
            // remove the id from seasonal variations!
            for( auto &container : ts.tile_ids_by_season ) {
                if( container.contains( it->first ) ) {
                    container.erase( it->first );
                }
            }
            // remove id from full list of ids
            ts.tile_ids.erase( it++ );
        } else {
            ++it;
        }
    }

    if( !ts.find_tile_type( "unknown" ) ) {
        dbg( DL::Warn ) << "The tileset you're using has no 'unknown' tile defined!";
    }
    ensure_default_item_highlight();

#if defined(DYNAMIC_ATLAS)
    ts.tileset_atlas->end_batch();
    for( const auto &[index, sprite] : placed_sprites ) {
        auto [tex, rect] = ts.tileset_atlas->sprite_texture( sprite );
        const auto key = tileset_lookup_key{ index, TILESET_NO_MASK, tileset_fx_type::none, TILESET_NO_COLOR, TILESET_NO_WARP, point_zero };
        const auto [_, ok] = ts.tile_lookup.emplace( key, tileset::tile_lookup_entry{ texture( std::move( tex ), rect ), point_zero } );
        if( !ok ) {
            dbg( DL::Error ) << "dynamic atlas hash collision, you will likely see minor graphical issues" <<
                             std::endl;
        }
    }
#endif
}

namespace
{

/// Starts decoding the images of tileset `tileset_id`, unless `context` has it loaded already.
auto decode_tileset_images_ahead( const cata_tiles *const context,
                                  const std::string &tileset_id ) -> void
{
    const auto *const current = context == nullptr ? nullptr : context->current_tileset();
    if( current != nullptr && current->get_tileset_id() == tileset_id ) {
        // Loaded already. Should it get reloaded anyway, the images are decoded then.
        return;
    }
    const auto tset_iter = TILESETS.find( tileset_id );
    if( tset_iter == TILESETS.end() ) {
        return;
    }
    const auto &tileset_root = tset_iter->second;
    auto json_conf = std::string{};
    auto tileset_path = std::string{};
    get_tile_information( tileset_root + '/' + PATH_INFO::tileset_conf(), json_conf, tileset_path );
    const auto json_path = tileset_root + '/' + json_conf;
    if( !file_exist( json_path ) ) {
        return;
    }
    try {
        memory_istream config_file( read_entire_file( json_path ) );
        JsonIn config_json( config_file );
        const auto config = config_json.get_object();
        config.allow_omitted_members();
        if( config.has_array( "tiles-new" ) ) {
            ::decode_images_ahead( tilesheet_image_paths( config, tileset_root ) );
        }
    } catch( const JsonError & ) {
        // Loading the tileset reports what is wrong with its config.
    }
}

} // namespace

auto tileset_loading::start_ahead() -> void
{
    if( !tilecontext || !use_tiles ) {
        return;
    }
    const auto tileset_id = get_option<std::string>( "TILES" );
#if defined(DYNAMIC_ATLAS)
    // Images of the base config are decoded from within the base phase.
    const auto base_phase_started = start_base_phase_ahead( *tilecontext, tileset_id );
#else
    const auto base_phase_started = false;
#endif
    if( !base_phase_started ) {
        decode_tileset_images_ahead( tilecontext.get(), tileset_id );
    }
    const auto overmap_tileset_id = get_option<std::string>( "OVERMAP_TILES" );
    if( use_tiles_overmap && overmap_tileset_id != tileset_id ) {
        decode_tileset_images_ahead( overmap_tilecontext.get(), overmap_tileset_id );
    }
}

auto tileset_loading::discard_ahead() -> void
{
#if defined(DYNAMIC_ATLAS)
    if( auto &ahead = pending_ahead_load() ) {
        ahead->base_loaded.wait();
        ahead.reset();
    }
#endif
    const auto lock = std::scoped_lock( pending_images().mutex );
    pending_images().images.clear();
}

auto tileset_loading::load_for_active_world() -> void
{
    if( !tilecontext || !use_tiles ) {
        return;
    }
    tilecontext->load_tileset(
        get_option<std::string>( "TILES" ),
        world_generator->active_world->info->active_mod_order,
        /*precheck=*/false,
        /*force=*/false,
        /*pump_events=*/true
    );
}

void tileset_loader::load_internal( const JsonObject &config, const std::string &tileset_root,
                                    const std::string &img_path, const bool pump_events )
{
    const auto image_paths = config.has_array( "tiles-new" ) ?
                             tilesheet_image_paths( config, tileset_root ) : std::vector<std::string> {};
    // Images of this config not used after all (a tile definition failed to load) are dropped
    // here. Images decoded ahead for another tileset stay.
    const auto drop_pending_images = on_out_of_scope( [&image_paths]() {
        const auto lock = std::scoped_lock( pending_images().mutex );
        for( const auto &path : image_paths ) {
            pending_images().images.erase( path );
        }
    } );
    if( config.has_array( "tiles-new" ) ) {
        decode_images_ahead( image_paths );
        // new system, several entries
        // When loading multiple tileset images this defines where
        // the tiles from the most recently loaded image start from.
        for( const JsonObject &tile_part_def : config.get_array( "tiles-new" ) ) {
            const std::string tileset_image_path = tileset_root + '/' + tile_part_def.get_string( "file" );
            R = -1;
            G = -1;
            B = -1;
            if( tile_part_def.has_object( "transparency" ) ) {
                JsonObject tra = tile_part_def.get_object( "transparency" );
                R = tra.get_int( "R" );
                G = tra.get_int( "G" );
                B = tra.get_int( "B" );
            }
            sprite_width = tile_part_def.get_int( "sprite_width", ts.tile_width );
            sprite_height = tile_part_def.get_int( "sprite_height", ts.tile_height );
            // Now load the tile definitions for the loaded tileset image.
            sprite_offset.x = tile_part_def.get_int( "sprite_offset_x", 0 );
            sprite_offset.y = tile_part_def.get_int( "sprite_offset_y", 0 );
            sprite_offset_retracted.x = tile_part_def.get_int( "sprite_offset_x_retracted", sprite_offset.x );
            sprite_offset_retracted.y = tile_part_def.get_int( "sprite_offset_y_retracted", sprite_offset.y );
            sprite_pixelscale = tile_part_def.get_float( "pixelscale", 1.0f );
            const auto empty_ascii_fallback = tile_part_def.has_array( "ascii" ) &&
                                              tile_part_def.has_array( "tiles" ) && tile_part_def.get_array( "tiles" ).empty();
            if( !file_exist( tileset_image_path ) && empty_ascii_fallback ) {
                dbg( DL::Warn ) << "Skipping missing empty ASCII fallback tilesheet " << tileset_image_path;
                tile_part_def.get_array( "ascii" );
                continue;
            }
            // First load the tileset image to get the number of available tiles.
            dbg( DL::Info ) << "Attempting to Load Tileset file " << tileset_image_path;
            load_tileset( tileset_image_path, pump_events );
            load_tilejson_from_file( tile_part_def );
            if( tile_part_def.has_member( "ascii" ) ) {
                load_ascii( tile_part_def );
            }
            // Load state-based UV modifiers (opt-in feature for character rendering)
            if( tile_part_def.has_array( "state-modifiers" ) ) {
                load_state_modifiers( tile_part_def );
            }
            // Load global overlay filters for UV warping
            if( tile_part_def.has_array( "global-warp-whitelist" ) ) {
                ts.global_warp_whitelist.clear();
                for( const std::string &prefix : tile_part_def.get_array( "global-warp-whitelist" ) ) {
                    ts.global_warp_whitelist.push_back( prefix );
                }
            }
            if( tile_part_def.has_array( "global-warp-blacklist" ) ) {
                ts.global_warp_blacklist.clear();
                for( const std::string &prefix : tile_part_def.get_array( "global-warp-blacklist" ) ) {
                    ts.global_warp_blacklist.push_back( prefix );
                }
            }
            // Make sure the tile definitions of the next tileset image don't
            // override the current ones.
            offset += size;
            if( pump_events ) {
                inp_mngr.pump_events();
            }
        }
    } else if( config.has_array( "tiles" ) ) {
        // old system, no tile file path entry, only one array of tiles
        sprite_width = ts.tile_width;
        sprite_height = ts.tile_height;
        sprite_offset = point_zero;
        sprite_offset_retracted = point_zero;
        sprite_pixelscale = 1.0f;
        R = -1;
        G = -1;
        B = -1;
        dbg( DL::Info ) << "Attempting to Load Tileset file " << img_path;
        load_tileset( img_path, pump_events );
        load_tilejson_from_file( config );
        offset = size;
    }
    // If neither tiles-new nor tiles is present, this is a tints-only mod_tileset
    // Skip tile loading and continue to process tints, overlay_ordering, etc.

    // allows a tileset to override the order of mutation images being applied to a character
    if( config.has_array( "overlay_ordering" ) ) {
        load_overlay_ordering_into_array( config, ts.mutation_overlay_ordering );
    }

    // offset should be the total number of sprites loaded from every tileset image
    // eliminate any sprite references that are too high to exist
    // also eliminate negative sprite references


    // Tint pairs allow one overlay to tint another
    // Hair color tints effecting hair style overlays, for example
    // This lets you do sillier things than that, too
    // You could potentially tint a character's armor for customization purposes
    if( config.has_array( "tints" ) ) {
        const auto &colors = get_all_colors();
        // Result struct for color parsing - includes optional brightness from 4th hex pair
        struct color_parse_result {
            std::optional<SDL_Color> color;
            std::optional<float> brightness;
        };
        // Parse color string, supporting:
        //   - Named colors (e.g., "c_white")
        //   - 6-digit hex (e.g., "#FF00FF")
        //   - 8-digit hex (e.g., "#FF00FF80") - NOTE: 4th pair is BRIGHTNESS, not alpha!
        //     The 4th byte encodes brightness: 0x00=0.0, 0x80=1.0, 0xFF≈2.0
        //     This is intentionally NOT rgba to allow brightness > 1.0
        auto parse_color = [&colors]( const std::string & color_str ) -> color_parse_result {
            if( color_str.empty() )
            {
                return { std::nullopt, std::nullopt };
            }
            if( color_str.starts_with( '#' ) )
            {
                const std::string hex_part = color_str.substr( 1 );
                for( const char c : hex_part ) {
                    if( !std::isxdigit( c ) ) {
                        return { std::nullopt, std::nullopt };
                    }
                }
                const auto tmp_color = RGBColor::try_parse( color_str );
                if( tmp_color.has_value() ) {
                    if( hex_part.size() == 6 ) {
                        // Standard #RRGGBB format
                        return { .color = tmp_color, .brightness = std::nullopt };
                    }
                    if( hex_part.size() == 8 ) {
                        // Extended #RRGGBBMM format - 4th pair is brightness multiplier, NOT alpha
                        // 0x00 = 0.0 brightness, 0x80 = 1.0 brightness, 0xFF ≈ 2.0 brightness
                        const float brightness = static_cast<float>( tmp_color->a ) / 128.0f;
                        const auto color = RGBColor( tmp_color->r, tmp_color->g, tmp_color->b, 255 );
                        return { .color = color, .brightness = brightness };
                    }
                }
                return {std::nullopt, std::nullopt };
            }
            const nc_color curse_color = colors.name_to_color( color_str );
            if( curse_color == c_unset )
            {
                return { std::nullopt, std::nullopt };
            }
            return { static_cast<SDL_Color>( curses_color_to_RGB( curse_color ) ), std::nullopt };
        };

        auto parse_blend_mode = []( const std::string & str ) -> tint_blend_mode {
            return string_to_tint_blend_mode( str );
        };

        // Parse a tint_config from either a string or an object
        // When has_top_level is true, fg_color/bg_color must be strings (simple mode)
        auto parse_tint_config = [&parse_color, &parse_blend_mode]( const JsonObject & obj,
                                 const std::string & key,
                                 bool has_top_level, tint_blend_mode top_blend_mode,
                                 std::optional<float> top_contrast, std::optional<float> top_saturation,
        std::optional<float> top_brightness ) -> tint_config {
            tint_config cfg{};
            if( !obj.has_member( key ) )
            {
                return cfg;
            }

            if( obj.has_string( key ) )
            {
                // Simple string value - parse as color (may include brightness from 4th hex pair)
                auto [color, brightness] = parse_color( obj.get_string( key ) );
                cfg.color = color.value_or( TILESET_NO_COLOR );
                cfg.brightness = brightness.value_or( 1.0f );
                cfg.blend_mode = top_blend_mode;
                if( has_top_level ) {
                    cfg.contrast = top_contrast.value_or( 1.0f );
                    cfg.saturation = top_saturation.value_or( 1.0f );
                    cfg.brightness = top_brightness.value_or( 1.0f );
                }
            } else if( obj.has_object( key ) && !has_top_level )
            {
                // Complex object value - only allowed when no top-level contrast/saturation
                JsonObject color_obj = obj.get_object( key );
                auto [color, brightness] = parse_color( color_obj.get_string( "color", "" ) );
                cfg.color = color.value_or( TILESET_NO_COLOR );
                cfg.brightness = brightness.value_or( 1.0f );
                cfg.blend_mode = parse_blend_mode( color_obj.get_string( "blend_mode", "" ) );
                cfg.contrast = color_obj.get_float( "contrast", 1.0f );
                cfg.saturation = color_obj.get_float( "saturation", 1.0f );
                // Allow explicit brightness field to override hex-encoded brightness
                if( color_obj.has_float( "brightness" ) ) {
                    cfg.brightness = color_obj.get_float( "brightness" );
                }
            }
            return cfg;
        };

        for( const JsonObject &tint_def : config.get_array( "tints" ) ) {
            const std::string mut_id = tint_def.get_string( "id" );
            if( mut_id.empty() ) {
                continue;
            }

            // Check for top-level contrast/saturation
            std::optional<float> top_contrast;
            std::optional<float> top_saturation;
            std::optional<float> top_brightness;
            tint_blend_mode top_blend_mode = parse_blend_mode( tint_def.get_string( "blend_mode", "" ) );
            const bool has_top_level = tint_def.has_float( "contrast" ) || tint_def.has_float( "saturation" );
            if( tint_def.has_float( "contrast" ) ) {
                top_contrast = tint_def.get_float( "contrast" );
            }
            if( tint_def.has_float( "saturation" ) ) {
                top_saturation = tint_def.get_float( "saturation" );
            }
            if( tint_def.has_float( "brightness" ) ) {
                top_brightness = tint_def.get_float( "brightness" );
            }

            tint_config fg = parse_tint_config( tint_def, "fg", has_top_level, top_blend_mode,
                                                top_contrast, top_saturation, top_brightness );
            tint_config bg = parse_tint_config( tint_def, "bg", has_top_level, top_blend_mode,
                                                top_contrast, top_saturation, top_brightness );

            if( fg.has_value() || bg.has_value() ) {
                ts.tints[mut_id] = { bg, fg };
            }
        }
    }

    if( config.has_array( "tint_pairs" ) ) {
        for( const JsonObject &tint_def : config.get_array( "tint_pairs" ) ) {
            const std::string source_type = tint_def.get_string( "source_type" );
            const std::string target_type = tint_def.get_string( "target_type" );
            const bool override = tint_def.get_bool( "override", false );
            if( source_type.empty() || target_type.empty() ) {
                continue;
            }
            ts.tint_pairs[target_type] = { source_type, override };
        }
    }
}

std::pair<std::string, bool> tileset::get_tint_controller( const std::string &tint_type )
{
    if( tint_pairs.contains( tint_type ) ) {
        return tint_pairs[tint_type];
    }
    return {};
}

const color_tint_pair *tileset::get_tint( const std::string &tint_id )
{
    if( tints.contains( tint_id ) ) {
        return &tints[tint_id];
    }
    return nullptr;
}

bool tileset::try_get_tint( const std::string &tint_id, color_tint_pair &tint )
{
    if( tints.contains( tint_id ) ) {
        tint = tints[tint_id];
        return true;
    }
    return false;
}

void tileset_loader::process_variations_after_loading( weighted_int_list<std::vector<int>> &vs )
{
    // loop through all of the variations
    for( auto &v : vs ) {
        // in a given variation, erase any invalid sprite ids
        v.obj.erase(
            std::remove_if(
                v.obj.begin(),
                v.obj.end(),
        [&]( int id ) {
            return id >= offset || id < 0;
        } ),
        v.obj.end()
        );
    }
    // erase any variations with no valid sprite ids left
    vs.erase(
        std::remove_if(
            vs.begin(),
            vs.end(),
    [&]( const weighted_object<int, std::vector<int>> &o ) {
        return o.obj.empty();
    }
        ),
    vs.end()
    );
    // populate the bookkeeping table used for selecting sprite variations
    vs.precalc();
}

void tileset_loader::add_ascii_subtile( tile_type &curr_tile, const std::string &t_id,
                                        int sprite_id,
                                        const std::string &s_id )
{
    const std::string m_id = t_id + "_" + s_id;
    tile_type curr_subtile;
    curr_subtile.sprite.fg.add( std::vector<int>( {sprite_id} ), 1 );
    curr_subtile.masks.tint.fg.add( std::vector<int>( {TILESET_NO_MASK} ), 1 );
    curr_subtile.offset = sprite_offset;
    curr_subtile.offset_retracted = sprite_offset_retracted;
    curr_subtile.pixelscale = sprite_pixelscale;
    curr_subtile.rotates = true;
    curr_tile.available_subtiles.push_back( s_id );
    tint_of_tile.erase( m_id );
    ts.create_tile_type( m_id, std::move( curr_subtile ) );
}

void tileset_loader::load_ascii( const JsonObject &config )
{
    if( !config.has_member( "ascii" ) ) {
        config.throw_error( "\"ascii\" section missing" );
    }
    for( const JsonObject &entry : config.get_array( "ascii" ) ) {
        load_ascii_set( entry );
    }
}

void tileset_loader::load_ascii_set( const JsonObject &entry )
{
    // tile for ASCII char 0 is at `in_image_offset`,
    // the other ASCII chars follow from there.
    const int in_image_offset = entry.get_int( "offset" );
    if( in_image_offset >= size ) {
        entry.throw_error( "invalid offset (out of range)", "offset" );
    }
    // color, of the ASCII char. Can be -1 to indicate all/default colors.
    int FG = -1;
    const std::string scolor = entry.get_string( "color", "DEFAULT" );
    if( scolor == "BLACK" ) {
        FG = catacurses::black;
    } else if( scolor == "RED" ) {
        FG = catacurses::red;
    } else if( scolor == "GREEN" ) {
        FG = catacurses::green;
    } else if( scolor == "YELLOW" ) {
        FG = catacurses::yellow;
    } else if( scolor == "BLUE" ) {
        FG = catacurses::blue;
    } else if( scolor == "MAGENTA" ) {
        FG = catacurses::magenta;
    } else if( scolor == "CYAN" ) {
        FG = catacurses::cyan;
    } else if( scolor == "WHITE" ) {
        FG = catacurses::white;
    } else if( scolor == "DEFAULT" ) {
        FG = -1;
    } else {
        entry.throw_error( "invalid color for ASCII", "color" );
    }
    // Add an offset for bold colors (ncurses has this bold attribute,
    // this mimics it). bold does not apply to default color.
    if( FG != -1 && entry.get_bool( "bold", false ) ) {
        FG += 8;
    }
    const int base_offset = offset + in_image_offset;
    // Finally load all 256 ASCII chars (actually extended ASCII)
    for( int ascii_char = 0; ascii_char < 256; ascii_char++ ) {
        const int index_in_image = ascii_char + in_image_offset;
        if( index_in_image < 0 || index_in_image >= size ) {
            // Out of range is ignored for now.
            continue;
        }
        const std::string id = get_ascii_tile_id( ascii_char, FG, -1 );
        tile_type curr_tile;
        curr_tile.offset = sprite_offset;
        curr_tile.offset_retracted = sprite_offset_retracted;
        curr_tile.pixelscale = sprite_pixelscale;
        curr_tile.masks.tint.fg.add( std::vector<int>( {TILESET_NO_MASK} ), 1 );
        auto &sprites = *( curr_tile.sprite.fg.add( std::vector<int>( {index_in_image + offset} ), 1 ) );
        switch( ascii_char ) {
            // box bottom/top side (horizontal line)
            case LINE_OXOX_C:
                sprites[0] = 205 + base_offset;
                break;
            // box left/right side (vertical line)
            case LINE_XOXO_C:
                sprites[0] = 186 + base_offset;
                break;
            // box top left
            case LINE_OXXO_C:
                sprites[0] = 201 + base_offset;
                break;
            // box top right
            case LINE_OOXX_C:
                sprites[0] = 187 + base_offset;
                break;
            // box bottom right
            case LINE_XOOX_C:
                sprites[0] = 188 + base_offset;
                break;
            // box bottom left
            case LINE_XXOO_C:
                sprites[0] = 200 + base_offset;
                break;
            // box bottom north T (left, right, up)
            case LINE_XXOX_C:
                sprites[0] = 202 + base_offset;
                break;
            // box bottom east T (up, right, down)
            case LINE_XXXO_C:
                sprites[0] = 208 + base_offset;
                break;
            // box bottom south T (left, right, down)
            case LINE_OXXX_C:
                sprites[0] = 203 + base_offset;
                break;
            // box X (left down up right)
            case LINE_XXXX_C:
                sprites[0] = 206 + base_offset;
                break;
            // box bottom east T (left, down, up)
            case LINE_XOXX_C:
                sprites[0] = 184 + base_offset;
                break;
        }
        if( ascii_char == LINE_XOXO_C || ascii_char == LINE_OXOX_C ) {
            curr_tile.rotates = false;
            curr_tile.multitile = true;
            add_ascii_subtile( curr_tile, id, 206 + base_offset, "center" );
            add_ascii_subtile( curr_tile, id, 201 + base_offset, "corner" );
            add_ascii_subtile( curr_tile, id, 186 + base_offset, "edge" );
            add_ascii_subtile( curr_tile, id, 203 + base_offset, "t_connection" );
            add_ascii_subtile( curr_tile, id, 210 + base_offset, "end_piece" );
            add_ascii_subtile( curr_tile, id, 219 + base_offset, "unconnected" );
        }
        tint_of_tile.erase( id );
        ts.create_tile_type( id, std::move( curr_tile ) );
    }
}

void tileset_loader::load_tilejson_from_file( const JsonObject &config )
{
    if( !config.has_member( "tiles" ) ) {
        config.throw_error( "\"tiles\" section missing" );
    }

    for( const JsonObject &entry : config.get_array( "tiles" ) ) {
        std::vector<std::string> ids;
        if( entry.has_string( "id" ) ) {
            ids.push_back( entry.get_string( "id" ) );
        } else if( entry.has_array( "id" ) ) {
            ids = entry.get_string_array( "id" );
        }
        for( const std::string &t_id : ids ) {
            tile_type &curr_tile = load_tile( entry, t_id );
            curr_tile.offset = sprite_offset;
            curr_tile.offset_retracted = sprite_offset_retracted;
            curr_tile.pixelscale = sprite_pixelscale;
            const bool t_multi = entry.get_bool( "multitile", false );
            const bool t_rota = entry.get_bool( "rotates", t_multi );
            const int t_h3d = entry.get_int( "height_3d", 0 );
            const auto t_flags = entry.get_tags<flag_id>( "flags" );
            std::optional<RGBColor> t_tint;
            std::optional<size_t> t_tint_index;
            if( entry.has_string( "default_tint" ) ) {
                t_tint_index = tint_names.size();
                tint_names.push_back( entry.get_string( "default_tint" ) );
            } else {
                entry.read( "default_tint", t_tint );
            }
            const auto set_tint_name = [&]( const std::string & tile_id ) {
                if( t_tint_index ) {
                    tint_of_tile.insert_or_assign( tile_id, *t_tint_index );
                } else {
                    tint_of_tile.erase( tile_id );
                }
            };

            if( t_multi ) {
                // fetch additional tiles
                for( const JsonObject &subentry : entry.get_array( "additional_tiles" ) ) {
                    const std::string s_id = subentry.get_string( "id" );
                    const std::string m_id = t_id + "_" + s_id;
                    tile_type &curr_subtile = load_tile( subentry, m_id );
                    curr_subtile.offset = sprite_offset;
                    curr_subtile.offset_retracted = sprite_offset_retracted;
                    curr_subtile.pixelscale = sprite_pixelscale;
                    curr_subtile.rotates = true;
                    curr_subtile.is_multitile_subtile = std::ranges::find( multitile_keys,
                                                        s_id ) != multitile_keys.end();
                    curr_subtile.height_3d = t_h3d;
                    curr_subtile.animated = subentry.get_bool( "animated", false );
                    curr_subtile.default_tint = t_tint;
                    set_tint_name( m_id );
                    curr_subtile.flags = t_flags;
                    curr_tile.available_subtiles.push_back( s_id );
                }
            } else if( entry.has_array( "additional_tiles" ) ) {
                entry.throw_error( "Additional tiles defined, but 'multitile' is not true." );
            }

            // write the information of the base tile to curr_tile
            curr_tile.multitile = t_multi;
            curr_tile.rotates = t_rota;
            curr_tile.height_3d = t_h3d;
            curr_tile.default_tint = t_tint;
            set_tint_name( t_id );
            curr_tile.flags = t_flags;
            curr_tile.is_multitile_subtile = false;
            curr_tile.animated = entry.get_bool( "animated", false );
        }
    }
    dbg( DL::Info ) << "Tile Width: " << ts.tile_width << " Tile Height: " << ts.tile_height <<
                    " Tile Definitions: " << ts.tile_ids.size();
}

/**
 * Load a tile definition and add it to the @ref tileset::tile_ids map.
 * All loaded tiles go into one vector (@ref tileset::tile_values), their index in it is their id.
 * The JSON data (loaded here) contains tile ids relative to the associated image.
 * They are translated into global ids by adding the @p offset, which is the number of
 * previously loaded tiles (excluding the tiles from the associated image).
 * @param id The id of the new tile definition (which is the key in @ref tileset::tile_ids). Any existing
 * definition of the same id is overridden.
 * @return A reference to the loaded tile inside the @ref tileset::tile_ids map.
 */
tile_type &tileset_loader::load_tile( const JsonObject &entry, const std::string &id )
{
    tile_type curr_subtile;

    load_tile_spritelists( entry, curr_subtile.sprite.fg, "fg" );
    load_tile_spritelists( entry, curr_subtile.sprite.bg, "bg" );

    if( entry.has_array( "masks" ) ) {
        for( const JsonObject mask_entry : entry.get_array( "masks" ) ) {
            const auto mask_type = mask_entry.get_string( "type" );
            if( mask_type == "tint" ) {
                load_tile_spritelists( mask_entry, curr_subtile.masks.tint.fg, "fg" );
                load_tile_spritelists( mask_entry, curr_subtile.masks.tint.bg, "bg" );
            } else {
                debugmsg_of( DL::Warn, "Invalid tile mask type: %s", mask_type );
            }
        }
    }

    using vslist = tile_type::sprite_list;
    auto ensure_mask = [&]( vslist & mask, const vslist & sprite ) {
        if( ! mask.empty() ) {
            for( const auto& [a, b] :  std::views::zip( mask, sprite ) ) {
                if( ( a.weight != b.weight ) || ( a.obj.size() != b.obj.size() ) ) {
                    debugmsg( "Tile mask definition must match sprite: %s", id );
                    mask.clear();
                }
            }
        }

        if( mask.empty() ) {
            for( auto &l : sprite ) {
                auto tmp = std::vector<int>( l.obj.size(), TILESET_NO_MASK );
                mask.add( tmp, l.weight );
            }
        }
    };

    ensure_mask( curr_subtile.masks.tint.fg, curr_subtile.sprite.fg );
    ensure_mask( curr_subtile.masks.tint.bg, curr_subtile.sprite.bg );

    curr_subtile.has_om_transparency = entry.get_bool( "has_om_transparency", false );

    return ts.create_tile_type( id, std::move( curr_subtile ) );
}

void tileset_loader::load_tile_spritelists( const JsonObject &entry,
        weighted_int_list<std::vector<int>> &vs,
        const std::string &objname )
{
    // json array indicates rotations or variations
    if( entry.has_array( objname ) ) {
        JsonArray g_array = entry.get_array( objname );
        // int elements of array indicates rotations
        // create one variation, populate sprite_ids with list of ints
        if( g_array.test_int() ) {
            std::vector<int> v;
            for( const int entry : g_array ) {
                const int sprite_id = entry + sprite_id_offset;
                if( sprite_id >= 0 ) {
                    v.push_back( sprite_id );
                }
            }
            vs.add( v, 1 );
        }
        // object elements of array indicates variations
        // create one variation per object
        else if( g_array.test_object() ) {
            for( const JsonObject &vo : g_array ) {
                std::vector<int> v;
                int weight = vo.get_int( "weight" );
                // negative weight is invalid
                if( weight < 0 ) {
                    vo.throw_error( "Invalid weight for sprite variation (<0)", objname );
                }
                // int sprite means one sprite
                if( vo.has_int( "sprite" ) ) {
                    const int sprite_id = vo.get_int( "sprite" ) + sprite_id_offset;
                    if( sprite_id >= 0 ) {
                        v.push_back( sprite_id );
                    }
                }
                // array sprite means rotations
                else if( vo.has_array( "sprite" ) ) {
                    for( const int entry : vo.get_array( "sprite" ) ) {
                        const int sprite_id = entry + sprite_id_offset;
                        if( sprite_id >= 0 ) {
                            v.push_back( sprite_id );
                        }
                    }
                }
                if( v.size() != 1 &&
                    v.size() != 2 &&
                    v.size() != 4 ) {
                    vo.throw_error( "Invalid number of sprites (not 1, 2, or 4)", objname );
                }
                vs.add( v, weight );
            }
        }
    }
    // json int indicates a single sprite id
    else if( entry.has_int( objname ) && entry.get_int( objname ) >= 0 ) {
        vs.add( std::vector<int>( {entry.get_int( objname ) + sprite_id_offset} ), 1 );
    }
}

void tileset_loader::load_state_modifiers( const JsonObject &config )
{
    if( !config.has_array( "state-modifiers" ) ) {
        return;
    }

    for( const JsonObject &mod_group : config.get_array( "state-modifiers" ) ) {
        state_modifier_group group;
        group.group_id = mod_group.get_string( "id" );
        group.override_lower = mod_group.get_bool( "override", false );
        group.use_offset_mode = mod_group.get_bool( "use_offset", true );

        // Load optional overlay filters (prefix matching after "overlay_")
        if( mod_group.has_array( "whitelist" ) ) {
            for( const std::string &prefix : mod_group.get_array( "whitelist" ) ) {
                group.whitelist.push_back( prefix );
            }
        }
        if( mod_group.has_array( "blacklist" ) ) {
            for( const std::string &prefix : mod_group.get_array( "blacklist" ) ) {
                group.blacklist.push_back( prefix );
            }
        }

        if( !mod_group.has_array( "tiles" ) ) {
            mod_group.throw_error( "state-modifier group must have a 'tiles' array" );
        }

        for( const JsonObject &tile_entry : mod_group.get_array( "tiles" ) ) {
            state_modifier_tile tile;
            tile.state_id = tile_entry.get_string( "id" );

            if( tile_entry.has_null( "fg" ) ) {
                // Null/identity modifier - no pixel modification
                tile.fg_sprite = std::nullopt;
            } else if( tile_entry.has_int( "fg" ) ) {
                const int fg_val = tile_entry.get_int( "fg" );
                if( fg_val >= 0 ) {
                    tile.fg_sprite = fg_val + sprite_id_offset;
                } else {
                    tile.fg_sprite = std::nullopt;
                }
            } else {
                // No fg specified - treat as null/identity
                tile.fg_sprite = std::nullopt;
            }

            // Load optional offset for oversized UV modifier sprites
            // Default to sprite_offset from the tileset config, but allow per-tile override
            tile.offset.x = tile_entry.get_int( "offset_x", sprite_offset.x );
            tile.offset.y = tile_entry.get_int( "offset_y", sprite_offset.y );

            group.tiles[tile.state_id] = std::move( tile );
        }

        // Normalize filter lists (sort and deduplicate) for consistent comparison
        std::sort( group.whitelist.begin(), group.whitelist.end() );
        group.whitelist.erase( std::unique( group.whitelist.begin(), group.whitelist.end() ),
                               group.whitelist.end() );
        std::sort( group.blacklist.begin(), group.blacklist.end() );
        group.blacklist.erase( std::unique( group.blacklist.begin(), group.blacklist.end() ),
                               group.blacklist.end() );

        // Check if a group with this ID and same filter configuration already exists.
        // Groups with the same ID but different whitelist/blacklist are distinct entries,
        // allowing different UV modifiers for different overlay types (e.g., wielded vs worn).
        auto existing = std::find_if( ts.state_modifiers.begin(), ts.state_modifiers.end(),
        [&group]( const state_modifier_group & g ) {
            return g.group_id == group.group_id
                   && g.whitelist == group.whitelist
                   && g.blacklist == group.blacklist;
        } );

        if( existing != ts.state_modifiers.end() ) {
            *existing = std::move( group );
            dbg( DL::Info ) << "Replaced state modifier group: " << existing->group_id;
        } else {
            ts.state_modifiers.push_back( std::move( group ) );
        }
    }

    dbg( DL::Info ) << "Total state modifier groups: " << ts.state_modifiers.size();
}

static int divide_round_down( int a, int b )
{
    if( b < 0 ) {
        a = -a;
        b = -b;
    }
    if( a >= 0 ) {
        return a / b;
    } else {
        return -( ( -a + b - 1 ) / b );
    }
}

void cata_tiles::draw( point dest, const tripoint_bub_ms &center, int width, int height,
                       std::multimap<point, formatted_text> &overlay_strings,
                       color_block_overlay_container &color_blocks )
{
    if( !g ) {
        return;
    }

#if defined(__ANDROID__)
    // Attempted bugfix for Google Play crash - prevent divide-by-zero if no tile width/height specified
    if( tile_width == 0 || tile_height == 0 ) {
        return;
    }
#endif

    ZoneScoped;
    {
        //set clipping to prevent drawing over stuff we shouldn't
        SDL_Rect clipRect = {dest.x, dest.y, width, height};
        printErrorIf( !SDL_SetRenderClipRect( renderer.get(), &clipRect ),
                      "SDL_SetRenderClipRect failed" );

        //fill render area with black to prevent artifacts where no new pixels are drawn
        geometry->rect( renderer, point{ clipRect.x, clipRect.y }, clipRect.w, clipRect.h, SDL_Color{ 0, 0, 0, 255 } );
    }

    point s;
    get_window_tile_counts( width, height, s.x, s.y );

    init_light();
    map &here = get_map();

    const bool iso_mode = tile_iso;

    const bool show_zones_overlay = g->show_zone_overlay && !iso_mode;

    struct zone_render_data {
        std::unordered_set<point_bub_ms> tiles;
        SDL_Color color;
        std::string name;
    };

    std::vector<zone_render_data> zones_to_draw;
    zones_to_draw.reserve( 64 );

    if( show_zones_overlay ) {
        const zone_manager &mgr = zone_manager::get_manager();
        std::ranges::for_each( mgr.get_zones(), [&]( const zone_manager::ref_const_zone_data & ref ) {
            const zone_data &zone = ref.get();
            if( !zone.get_enabled() ) {
                return;
            }

            const auto covered_points = get_zone_covered_points( zone );
            auto local_tiles = std::unordered_set<point_bub_ms>();
            std::ranges::for_each( covered_points, [&]( const tripoint_abs_ms & pos ) {
                if( pos.z() != center.z() ) {
                    return;
                }
                local_tiles.insert( abs_to_bub( pos ).xy() );
            } );

            if( !local_tiles.empty() ) {
                zones_to_draw.push_back( {
                    std::move( local_tiles ),
                    curses_color_to_SDL( zone.get_type().obj().color() ),
                    zone.get_name()
                } );
            }
        } );
    }

    const auto has_selected_zone = do_draw_zones;
    point_bub_ms selected_min = point_bub_ms::zero();
    point_bub_ms selected_max = point_bub_ms::zero();
    auto selected_z = 0;
    const auto has_custom_selected_zone = has_selected_zone && !zone_point_lookup.empty();
    if( has_selected_zone ) {
        const tripoint_bub_ms sel_start = zone_start + zone_offset;
        const tripoint_bub_ms sel_end = zone_end + zone_offset;
        selected_z = has_custom_selected_zone ? zone_points.front().z() : sel_start.z();
        if( has_custom_selected_zone ) {
            const auto min_x = std::ranges::minmax_element( zone_points, {},
            []( const tripoint_bub_ms & p ) { return p.x(); } );
            const auto min_y = std::ranges::minmax_element( zone_points, {},
            []( const tripoint_bub_ms & p ) { return p.y(); } );
            selected_min = point_bub_ms( min_x.min->x(), min_y.min->y() );
            selected_max = point_bub_ms( min_x.max->x(), min_y.max->y() );
        } else {
            selected_min = point_bub_ms( std::min( sel_start.x(), sel_end.x() ), std::min( sel_start.y(),
                                         sel_end.y() ) );
            selected_max = point_bub_ms( std::max( sel_start.x(), sel_end.x() ), std::max( sel_start.y(),
                                         sel_end.y() ) );
        }
    }

    if( has_selected_zone ) {
        const auto width = selected_max.x() - selected_min.x() + 1;
        const auto height = selected_max.y() - selected_min.y() + 1;
        if( width > 0 && height > 0 ) {
            const auto label = string_format( _( "(%dx%d)" ), width, height );
            const auto center = point_bub_ms( ( selected_min.x() + selected_max.x() ) / 2,
                                              ( selected_min.y() + selected_max.y() ) / 2 );
            overlay_strings.emplace( player_to_screen( center ) + point( tile_width / 2, 0 ),
                                     formatted_text( label, catacurses::white, direction::NORTH ) );
        }
    }

    o = iso_mode ? center.xy() : center.xy() - point( POSX, POSY );

    op = dest;
    // Rounding up to include incomplete tiles at the bottom/right edges
    screentile_width = divide_round_up( width, tile_width );
    screentile_height = divide_round_up( height, tile_height );

    const int min_col = 0;
    const int max_col = s.x;
    const int min_row = 0;
    const int max_row = s.y;

    //limit the render area to maximum view range (121x121 square centered on player)
    const int min_visible_x = g->u.bub_pos().x() % SEEX;
    const int min_visible_y = g->u.bub_pos().y() % SEEY;
    const int max_visible_x = ( g->u.bub_pos().x() % SEEX ) + ( g_mapsize - 1 ) * SEEX;
    const int max_visible_y = ( g->u.bub_pos().y() % SEEY ) + ( g_mapsize - 1 ) * SEEY;

    auto offscreen_memory_points = std::vector<point_bub_ms> {};
    const auto prepare_offscreen_memory_scan = [&]() {
        ZoneScopedN( "cata_tiles_prepare_offscreen_seen" );
        // Map memory should be at least the size of the view range
        // so that new tiles can be memorized, and at least the size of the display
        // since at farthest zoom displayed area may be bigger than view range.
        const auto min_mm_reg = point_bub_ms(
                                    std::min( o.x(), min_visible_x ),
                                    std::min( o.y(), min_visible_y )
                                );
        const auto max_mm_reg = point_bub_ms(
                                    std::max( s.x + o.x(), max_visible_x ),
                                    std::max( s.y + o.y(), max_visible_y )
                                );
        g->u.prepare_map_memory_region(
            bub_to_abs( tripoint_bub_ms( min_mm_reg, center.z() ) ),
            bub_to_abs( tripoint_bub_ms( max_mm_reg, center.z() ) )
        );
    };
    const auto already_drawn = half_open_rectangle<point>(
                                   point( min_col, min_row ), point( max_col, max_row ) );
    const auto offscreen_memory_xy_without_distance = [&]( const point_bub_ms & p ) {
        if( iso_mode ) {
            const auto col = p.y() + p.x() + s.x / 2 - o.y() - o.x();
            const auto row = p.y() - p.x() + s.y / 2 - o.y() + o.x();
            return !already_drawn.contains( point( col, row ) );
        }
        const auto screen_x = p.x() - o.x();
        const auto screen_y = p.y() - o.y();
        return screen_x < min_col || screen_x >= max_col ||
               screen_y < min_row || screen_y >= max_row;
    };
    const auto offscreen_memory_xy = [&]( const point_bub_ms & p ) {
        if( trigdist ? rl_dist( p, center.xy() ) > g_max_view_distance :
            square_dist( p, center.xy() ) > g_max_view_distance ) {
            return false;
        }
        return offscreen_memory_xy_without_distance( p );
    };
    const auto build_full_offscreen_memory_scan = [&]() {
        ZoneScopedN( "cata_tiles_prepare_offscreen_candidates" );
        const auto scan_distance_table = trigdist ?
        &get_rl_dist_lookup_table( rl_dist_lookup_table_dimensions{
            .max_dx = std::max( std::abs( min_visible_x - center.x() ),
                                std::abs( max_visible_x - center.x() ) ),
            .max_dy = std::max( std::abs( min_visible_y - center.y() ),
                                std::abs( max_visible_y - center.y() ) ),
            .max_dz = 0,
            .trigdist = trigdist,
        } ) :
            nullptr;
        offscreen_memory_points.clear();
        offscreen_memory_points.reserve( static_cast<size_t>( ( max_visible_x - min_visible_x + 1 ) *
                                         ( max_visible_y - min_visible_y + 1 ) ) );
        for( const auto mem_y : std::views::iota( min_visible_y, max_visible_y + 1 ) ) {
            const auto dy = std::abs( mem_y - center.y() );
            for( const auto mem_x : std::views::iota( min_visible_x, max_visible_x + 1 ) ) {
                const auto dx = std::abs( mem_x - center.x() );
                const auto dist = scan_distance_table != nullptr ?
                                  scan_distance_table->distance_2d( dx, dy ) :
                                  std::max( dx, dy );
                if( dist > g_max_view_distance ) {
                    continue;
                }
                if( !offscreen_memory_xy_without_distance( point_bub_ms( mem_x, mem_y ) ) ) {
                    continue;
                }
                offscreen_memory_points.emplace_back( mem_x, mem_y );
            }
        }
        TracyPlot( "Cata Tiles Offscreen Memory Candidates",
                   static_cast<int64_t>( offscreen_memory_points.size() ) );
    };
    const auto run_visibility_independent_work = [&]() {
        if( submap_loader.has_deferred_lazy_border_work() ) {
            submap_loader.process_deferred_lazy_border_work();
        }
        prepare_offscreen_memory_scan();
    };
    const auto run_visibility_pending_work = [&]() {
        ZoneScopedN( "cata_tiles_visibility_pending_work" );
        run_visibility_independent_work();
    };

    const auto cache_z = g->visibility_cache_z();
    const auto visibility_dirty = here.get_cache_ref( cache_z ).visibility_cache_dirty ||
                                  here.get_cache_ref( center.z() ).visibility_cache_dirty;
    if( visibility_dirty ) {
        here.update_visibility_cache( cache_z, run_visibility_pending_work );
    } else {
        ZoneScopedN( "cata_tiles_visibility_clean_work" );
        run_visibility_independent_work();
    }

    const visibility_variables &cache = here.get_visibility_variables_cache();

    idle_animations.set_enabled( get_option<bool>( "ANIMATIONS" ) );
    idle_animations.prepare_for_redraw();

    //set up a default tile for the edges outside the render area
    visibility_type offscreen_type = VIS_DARK;
    if( cache.u_is_boomered ) {
        offscreen_type = VIS_BOOMER_DARK;
    }

    //retrieve night vision goggle status once per draw
    auto vision_cache = g->u.get_vision_modes();
    nv_goggles_activated = vision_cache[NV_GOGGLES];
    env_goggles_activated = vision_cache[ENV_GOGGLES];

    // check that the creature for which we'll draw the visibility map is still alive at that point
    if( g->display_overlay_state( ACTION_DISPLAY_VISIBILITY ) && g->displaying_visibility_creature ) {
        const Creature *creature = g->displaying_visibility_creature;
        const auto is_same_creature_predicate = [&creature]( const Creature & c ) {
            return creature == &c;
        };
        if( g->get_creature_if( is_same_creature_predicate ) == nullptr )  {
            g->displaying_visibility_creature = nullptr;
        }
    }
    const point half_tile( tile_width / 2, 0 );
    const point quarter_tile( tile_width / 4, tile_height / 4 );
    if( g->display_overlay_state( ACTION_DISPLAY_VEHICLE_AI ) ) {
        for( const wrapped_vehicle &elem : here.get_vehicles() ) {
            const vehicle &veh = *elem.v;
            const auto veh_pos = veh.bub_ms_location().xy();
            for( const auto &overlay_data : veh.get_debug_overlay_data() ) {
                const auto pt = veh_pos + std::get<0>( overlay_data );
                const int color = std::get<1>( overlay_data );
                const std::string &text = std::get<2>( overlay_data );
                overlay_strings.emplace( player_to_screen( pt ),
                                         formatted_text( text, color,
                                                 text_alignment::left ) );
            }
        }
    }

    std::vector<tile_render_info> &draw_points = *draw_points_cache;
    int min_z = OVERMAP_HEIGHT;
    draw_points.clear();

    {
        ZoneScopedN( "cata_tiles_build_draw_points" );
        for( const auto row : std::views::iota( min_row, max_row ) ) {

            for( const auto col : std::views::iota( min_col, max_col ) ) {
                int temp_x;
                int temp_y;
                if( iso_mode ) {
                    //in isometric, rows and columns represent a checkerboard screen space, and we place
                    //the appropriate tile in valid squares by getting position relative to the screen center.
                    if( modulo( row - s.y / 2, 2 ) != modulo( col - s.x / 2, 2 ) ) {
                        continue;
                    }
                    temp_x = divide_round_down( col - row - s.x / 2 + s.y / 2, 2 ) + o.x();
                    temp_y = divide_round_down( row + col - s.y / 2 - s.x / 2, 2 ) + o.y();
                } else {
                    temp_x = col + o.x();
                    temp_y = row + o.y();
                }

                bool invis = ( temp_y < min_visible_y || temp_y > max_visible_y || temp_x < min_visible_x ||
                               temp_x > max_visible_x ) &&
                             ( has_memory_at( {temp_x, temp_y, center.z()} ) || has_draw_override( {temp_x, temp_y, center.z()} ) );



                // Add scent value to the overlay_strings list for every visible tile when displaying scent
                if( g->display_overlay_state( ACTION_DISPLAY_SCENT ) && !invis ) {
                    const int scent_value = g->scent.get( {temp_x, temp_y, center.z()} );
                    if( scent_value > 0 ) {
                        overlay_strings.emplace( player_to_screen( point_bub_ms( temp_x, temp_y ) ) + point( tile_width / 2,
                                                 0 ),
                                                 formatted_text( std::to_string( scent_value ), 8 + catacurses::yellow,
                                                         direction::NORTH ) );
                    }
                }

                // Add scent type to the overlay_strings list for every visible tile when displaying scent
                if( g->display_overlay_state( ACTION_DISPLAY_SCENT_TYPE ) && !invis ) {
                    const scenttype_id scent_type = g->scent.get_type( {temp_x, temp_y, center.z()} );
                    if( !scent_type.is_empty() ) {
                        overlay_strings.emplace( player_to_screen( point_bub_ms( temp_x, temp_y ) ) + point( tile_width / 2,
                                                 0 ),
                                                 formatted_text( scent_type.c_str(), 8 + catacurses::yellow,
                                                         direction::NORTH ) );
                    }
                }

                if( g->display_overlay_state( ACTION_DISPLAY_RADIATION ) ) {
                    const auto rad_override = radiation_override.find( {temp_x, temp_y, center.z()} );
                    const bool rad_overridden = rad_override != radiation_override.end();
                    if( rad_overridden || !invis ) {
                        const int rad_value = rad_overridden ? rad_override->second : here.get_radiation( {temp_x, temp_y, center.z()} );
                        catacurses::base_color col;
                        if( rad_value > 0 ) {
                            col = catacurses::green;
                        } else {
                            col = catacurses::cyan;
                        }
                        overlay_strings.emplace( player_to_screen( point_bub_ms( temp_x, temp_y ) ) + point( tile_width / 2,
                                                 0 ),
                                                 formatted_text( std::to_string( rad_value ), 8 + col, direction::NORTH ) );
                    }
                }

                // Add temperature value to the overlay_strings list for every visible tile when displaying temperature
                if( g->display_overlay_state( ACTION_DISPLAY_TEMPERATURE ) && !invis ) {
                    const auto tile_pos = point_bub_ms( temp_x, temp_y );
                    const auto temp = get_weather().get_temperature( map_local_to_abs( here,
                                      tripoint_bub_ms( tile_pos, center.z() ) ) );
                    auto block_color = temperature_heatmap_color( temp );
                    block_color.a = 100;
                    color_blocks.first = SDL_BLENDMODE_BLEND;
                    color_blocks.second.emplace( player_to_screen( tile_pos ), block_color );
                    const auto display_option = get_option<std::string>( "USE_CELSIUS" );
                    const int temp_value = display_option == "kelvin" ? units::to_kelvins( temp )
                                           : display_option == "fahrenheit" ? units::to_fahrenheit( temp )
                                           : units::to_celsius( temp );

                    overlay_strings.emplace( player_to_screen( tile_pos ) + point( tile_width / 2, 0 ),
                                             formatted_text( std::to_string( temp_value ), catacurses::white + 8,
                                                     direction::NORTH ) );
                }

                if( g->display_overlay_state( ACTION_DISPLAY_VISIBILITY ) &&
                    g->displaying_visibility_creature && !invis ) {
                    const bool visibility = g->displaying_visibility_creature->sees( {temp_x, temp_y, center.z()} );

                    // color overlay.
                    auto block_color = visibility ? windowsPalette[catacurses::green] : SDL_Color{ 192, 192, 192, 255 };
                    block_color.a = 100;
                    color_blocks.first = SDL_BLENDMODE_BLEND;
                    color_blocks.second.emplace( player_to_screen( point_bub_ms( temp_x, temp_y ) ), block_color );

                    // overlay string
                    std::string visibility_str = visibility ? "+" : "-";
                    overlay_strings.emplace(
                        player_to_screen( point_bub_ms( temp_x, temp_y ) ) + point( tile_width / 4, tile_height / 4 ),
                        formatted_text( visibility_str, catacurses::black, direction::NORTH ) );
                }

                static std::vector<SDL_Color> lighting_colors;
                // color hue in the range of [0..10], 0 being white,  10 being blue
                auto draw_debug_tile = [&]( const int color_hue, const std::string & text ) {
                    if( lighting_colors.empty() ) {
                        SDL_Color white = { 255, 255, 255, 255 };
                        SDL_Color blue = { 0, 0, 255, 255 };
                        lighting_colors = color_linear_interpolate( white, blue, 9 );
                    }
                    point tile_pos = player_to_screen( point_bub_ms( temp_x, temp_y ) );

                    // color overlay
                    SDL_Color color = lighting_colors[std::min( std::max( 0, color_hue ), 10 )];
                    color.a = 100;
                    color_blocks.first = SDL_BLENDMODE_BLEND;
                    color_blocks.second.emplace( tile_pos, color );

                    // string overlay
                    overlay_strings.emplace( tile_pos + quarter_tile, formatted_text( text, catacurses::black,
                                             direction::NORTH ) );
                };

                if( g->display_overlay_state( ACTION_DISPLAY_LIGHTING ) ) {
                    if( g->displaying_lighting_condition == 0 ) {
                        const float light = here.ambient_light_at( {temp_x, temp_y, center.z()} );
                        // note: lighting will be constrained in the [1.0, 11.0] range.
                        const int intensity = static_cast<int>( std::max( 1.0, LIGHT_AMBIENT_LIT - light + 1.0 ) ) - 1;
                        draw_debug_tile( intensity, string_format( "%.1f", light ) );
                    }
                }

                if( g->display_overlay_state( ACTION_DISPLAY_TRANSPARENCY ) ) {
                    const float tr = here.light_transparency( {temp_x, temp_y, center.z()} );
                    const int intensity =  tr <= LIGHT_TRANSPARENCY_SOLID ? 10 :  static_cast<int>
                                           ( ( tr - LIGHT_TRANSPARENCY_OPEN_AIR ) * 8 );
                    draw_debug_tile( intensity, string_format( "%.2f", tr ) );
                }

                if( g->display_overlay_state( ACTION_DISPLAY_OUTSIDE ) ) {
                    // Use the flat level_cache directly: it includes Phase3 vehicle overrides
                    // (outside=false / sheltered=true for covered vehicle tiles) that the
                    // lazy per-submap rebuild path does not reflect.
                    const auto &ov_ch = here.access_cache( center.z() );
                    if( ov_ch.inbounds( point_bub_ms( temp_x, temp_y ) ) ) {
                        const int ov_idx = ov_ch.idx( temp_x, temp_y );
                        const bool outside = ov_ch.outside_cache[ov_idx];
                        const bool sheltered = ov_ch.sheltered_cache[ov_idx];
                        // Three states: open field (green), overhang (yellow), indoors (red)
                        SDL_Color block_color;
                        std::string label;
                        if( outside && !sheltered ) {
                            block_color = { 0, 200, 0, 100 };   // green - fully open
                            label = "O";
                        } else if( outside && sheltered ) {
                            block_color = { 200, 200, 0, 100 };  // yellow - overhang
                            label = "S";
                        } else {
                            block_color = { 200, 0, 0, 100 };    // red - indoors
                            label = "I";
                        }
                        color_blocks.first = SDL_BLENDMODE_BLEND;
                        color_blocks.second.emplace( player_to_screen( point_bub_ms( temp_x, temp_y ) ), block_color );
                        overlay_strings.emplace(
                            player_to_screen( point_bub_ms( temp_x, temp_y ) ) + point( tile_width / 4, tile_height / 4 ),
                            formatted_text( label, catacurses::black, direction::NORTH ) );
                    }
                }

                if( g->display_overlay_state( ACTION_DISPLAY_SOUND_ABSORPTION ) ) {
                    const auto &ov_ch = here.access_cache( center.z() );
                    if( ov_ch.inbounds( point_bub_ms( temp_x, temp_y ) ) ) {
                        const int ov_idx = ov_ch.idx( temp_x, temp_y );
                        const auto absorption = ov_ch.absorption_cache[ov_idx];
                        // We have 3 states of base terrain absorption, 3 states of furniture/wall provided absorption, and possibly snow.
                        catacurses::base_color col;
                        SDL_Color block_color;

                        // Step through our most likely options.
                        if( absorption == SOUND_ABSORPTION_OPEN_FIELD ) {
                            block_color = { 0, 255, 0, 100 };   // Light Green - Open, no sound absorption
                            col = catacurses::black;
                        } else if( absorption == SOUND_ABSORPTION_LIGHT_VEGITATION ) {
                            block_color = { 0, 200, 0, 100 };    // Green - Light Vegitation/Farmland
                            col = catacurses::white;
                        } else if( absorption == SOUND_ABSORPTION_FOREST_FALL ) {
                            block_color = { 150, 150, 0, 100 };    // Yellow - Forest-Fall
                            col = catacurses::red;
                        } else if( absorption == SOUND_ABSORPTION_FOREST ) {
                            block_color = { 0, 150, 0, 100 };    // Dark Green - Forest
                            col = catacurses::white;
                        } else if( absorption > SOUND_ABSORPTION_WALL ) {
                            block_color = { 150, 50, 200, 100 };   // Purple-Ish - Sound absorption higher than that of a wall. Something Funky has happened.
                            col = catacurses::red;
                        } else if( absorption == SOUND_ABSORPTION_WALL ) {
                            block_color = { 200, 0, 0, 100 };  // Red - Wall
                            col = catacurses::blue;
                        } else if( absorption > SOUND_ABSORPTION_THICK_BARRIER ) {
                            block_color = { 200, 80, 0, 100 };    // Orange - Thick Barrier +
                            col = catacurses::red;
                        } else if( absorption == SOUND_ABSORPTION_THICK_BARRIER ) {
                            block_color = { 255, 130, 0, 100 };    // Light Orange - Thick Barrier
                            col = catacurses::white;
                        } else if( absorption > SOUND_ABSORPTION_BARRIER ) {
                            block_color = { 0, 0, 255, 100 };    // Blue - Barrier +
                            col = catacurses::red;
                        } else if( absorption == SOUND_ABSORPTION_BARRIER ) {
                            block_color = { 0, 0, 150, 100 };    // Light Blue - Barrier
                            col = catacurses::white;
                        } else {
                            // Our remaining case is if a tile has more absorption than a forest but less than a barrier, which means snow.
                            block_color = { 255, 255, 255, 255 };    // White - Snow
                            col = catacurses::black;
                        }
                        color_blocks.first = SDL_BLENDMODE_BLEND;
                        color_blocks.second.emplace( player_to_screen( point_bub_ms( temp_x, temp_y ) ), block_color );
                        overlay_strings.emplace(
                            player_to_screen( point_bub_ms( temp_x, temp_y ) ) + point( tile_width / 4, tile_height / 4 ),
                            formatted_text( std::to_string( absorption ), 8 + col, direction::NORTH ) );
                    }
                }

                if( g->display_overlay_state( ACTION_DISPLAY_SOUND_WALLS ) ) {
                    const auto &ov_ch = here.access_cache( center.z() );
                    if( ov_ch.inbounds( point_bub_ms( temp_x, temp_y ) ) ) {
                        const int ov_idx = ov_ch.idx( temp_x, temp_y );
                        const bool swall = ov_ch.sound_wall_cache[ov_idx];
                        // Two: open field (green), Sound wall (red)
                        SDL_Color block_color;
                        std::string label;
                        if( !swall ) {
                            block_color = { 0, 200, 0, 100 };   // green - No sound wall
                            label = "O";
                        } else {
                            block_color = { 200, 0, 0, 100 };    // red - Sound wall
                            label = "W";
                        }
                        color_blocks.first = SDL_BLENDMODE_BLEND;
                        color_blocks.second.emplace( player_to_screen( point_bub_ms( temp_x, temp_y ) ), block_color );
                        overlay_strings.emplace(
                            player_to_screen( point_bub_ms( temp_x, temp_y ) ) + point( tile_width / 4, tile_height / 4 ),
                            formatted_text( label, catacurses::black, direction::NORTH ) );
                    }
                }

                lit_level ll = lit_level::BLANK;
                int last_vis = center.z() + 1;
                lit_level last_vis_ll = lit_level::BLANK;
                bool drew_occluded_overlay = false;
                bool had_visible_open_air = false;
                const int &x = temp_x;
                const int &y = temp_y;
                const auto queue_draw_point = [&]( tile_render_info info ) {
                    info.screen_row = row;
                    draw_points.push_back( info );
                };

                const bool in_vis_bounds = ( y >= min_visible_y && y <= max_visible_y && x >= min_visible_x &&
                                             x <= max_visible_x );
                for( int z = center.z(); z >= -OVERMAP_DEPTH; z-- ) {
                    ZoneScopedN( "cata_tiles_queue_draw_points" );
                    const auto &ch = here.access_cache( z );

                    const tripoint_bub_ms pos( temp_x, temp_y, z );

                    const bool in_map_bounds = here.inbounds( pos );

                    const bool has_memory = has_memory_at( pos );

                    const bool stop_on_memory = z != center.z() && has_memory &&
                                                ( !in_map_bounds || here.ter( pos ) != t_open_air );

                    ll = ch.inbounds( {x, y} ) ? ch.visibility_cache[ch.idx( x, y )] : lit_level::BLANK;
                    const auto visibility = here.get_visibility( ll, cache );
                    if( in_map_bounds ) {
                        if( !would_apply_vision_effects( visibility ) ) {
                            if( here.ter( pos ) != t_open_air ) {
                                last_vis = z;
                                last_vis_ll = ll;
                            } else {
                                had_visible_open_air = true;
                            }
                        } else if( !has_memory && z < center.z() &&
                                   visibility == visibility_type::VIS_HIDDEN ) {
                            if( !drew_occluded_overlay ) {
                                drew_occluded_overlay = true;
                                // Draw a depth-faded semi-transparent overlay for the topmost occluded tile.
                                const tile_search_params dark_tile{ "lighting_lowlight_dark", C_LIGHTING,
                                                                    empty_string, 0, 0 };
                                draw_from_id_string( dark_tile, pos, std::nullopt, std::nullopt,
                                                     lit_level::LIT, false, center.z() - z, false );
                            }
                        }
                    }

                    const auto low_override = draw_below_override.find( pos );
                    const bool low_overridden = low_override != draw_below_override.end();
                    if( low_overridden ? !low_override->second :
                        ( in_map_bounds && ( here.dont_draw_lower_floor( pos ) || stop_on_memory ) )
                        || ( !in_map_bounds && ( has_memory || pos.z() <= 0 ) ) ) {
                        // invisible to normal eyes
                        bool invisible[5];
                        invisible[0] = false;

                        if( !in_vis_bounds ) {
                            if( has_memory ) {
                                ll = lit_level::MEMORIZED;
                                invisible[0] = true;
                            } else if( has_draw_override( pos ) ) {
                                ll = lit_level::DARK;
                                invisible[0] = true;
                            } else {
                                apply_vision_effects( pos, offscreen_type );
                                break;
                            }
                        }

                        const auto height_3d = ( pos.z() - center.z() ) * tileset_ptr->get_zlevel_height();

                        for( const auto i : std::views::iota( 0, 4 ) ) {
                            ZoneScopedN( "cata_tiles_queue_draw_points_set_invisible" );
                            const tripoint np = pos.raw() + neighborhood[i];
                            invisible[1 + i] = np.y < min_visible_y || np.y > max_visible_y ||
                                               np.x < min_visible_x || np.x > max_visible_x ||
                                               would_apply_vision_effects( here.get_visibility( ch.visibility_cache[ch.idx( np.x, np.y )],
                                                       cache ) );
                        }

                        if( !invisible[0] && apply_vision_effects( pos, visibility ) ) {
                            // Vehicle tiles are blocked from the 3D FOV by their own floor cache,
                            // but are physically visible when the player descends through open air.
                            // Check this before the has_memory branch so that a memorized roof tile
                            // doesn't suppress the live visible render on subsequent frames.
                            if( had_visible_open_air && in_map_bounds && here.veh_at( pos ).has_value() ) {
                                const auto &ch_above = here.access_cache( pos.z() + 1 );
                                const lit_level above_ll = ch_above.inbounds( { pos.x(), pos.y() } )
                                                           ? ch_above.visibility_cache[ch_above.idx( pos.x(), pos.y() )]
                                                           : lit_level::BLANK;
                                invisible[0] = above_ll == lit_level::BLANK;
                                const auto vehicle_ll = above_ll != lit_level::BLANK ? above_ll : ll;
                                min_z = std::min( pos.z(), min_z );
                                queue_draw_point( tile_render_info( pos, height_3d, vehicle_ll, invisible ) );
                            } else {
                                if( has_draw_override( pos ) || has_memory ) {
                                    invisible[0] = true;
                                }
                                for( int cz = pos.z(); !invisible[0] && cz <= -center.z(); cz++ ) {
                                    const Creature *critter = g->critter_at( { pos.xy(), cz }, true );
                                    if( critter ) {
                                        enchantment_vision_id vision = g->u.sees_with_specials( *critter );
                                        if( vision.is_valid() && !vision.is_null() ) {
                                            if( !vision->use_normal_mon_tile() ) {
                                                invisible[0] = true;
                                            }
                                        } else if( g->u.sees_with_infrared( *critter ) ) {
                                            invisible[0] = true;
                                        }
                                    }
                                }
                                if( invisible[0] ) {
                                    min_z = std::min( pos.z(), min_z );
                                    queue_draw_point( tile_render_info( pos, height_3d, ll, invisible ) );
                                } else if( last_vis != center.z() + 1 ) {
                                    min_z = std::min( last_vis, min_z );
                                    queue_draw_point( tile_render_info( tripoint_bub_ms( pos.xy(), last_vis ),
                                                                        height_3d, last_vis_ll, invisible ) );
                                } else if( had_visible_open_air && in_map_bounds ) {
                                    // No vehicle and no solid last_vis — placeholder so cross-z
                                    // sprite draws (player character above) still execute.
                                    min_z = std::min( pos.z(), min_z );
                                    invisible[0] = true;
                                    queue_draw_point( tile_render_info( pos, height_3d, ll, invisible ) );
                                }
                            }

                        } else {
                            min_z = std::min( pos.z(), min_z );
                            queue_draw_point( tile_render_info( pos, height_3d, ll, invisible ) );
                        }
                        break;
                    }
                }
            }

        }

    }

    struct zlevel_layer {
        bool hide_unseen;
        decltype( &cata_tiles::draw_furniture ) function;
    };
    const auto base_drawing_layers = std::array{
        &cata_tiles::draw_furniture, &cata_tiles::draw_graffiti, &cata_tiles::draw_trap
    };
    const auto zlevel_drawing_layers = std::array{
        zlevel_layer{ true, &cata_tiles::draw_field_or_item },
        zlevel_layer{ false, &cata_tiles::draw_vpart },
        zlevel_layer{ true, &cata_tiles::draw_critter_at }
    };
    const auto final_drawing_layers = std::array{
        &cata_tiles::draw_zone_mark, &cata_tiles::draw_zombie_revival_indicators
    };

    const auto draw_zone_overlay_for = [&]( const tile_render_info & p ) {
        if( p.pos.z() != center.z() ) {
            return;
        }
        const auto screen_tl = player_to_screen( p.pos.xy() );
        const auto tile_rect = SDL_Rect{ screen_tl.x, screen_tl.y, tile_width, tile_height };
        const auto in_selected_zone = has_selected_zone && p.pos.z() == selected_z &&
                                      ( has_custom_selected_zone
                                        ? zone_point_lookup.contains( p.pos )
                                        : ( p.pos.x() >= selected_min.x() && p.pos.x() <= selected_max.x() &&
                                            p.pos.y() >= selected_min.y() && p.pos.y() <= selected_max.y() ) );
        auto selected_drawn = false;
        if( show_zones_overlay ) {
            for( const zone_render_data &zone : zones_to_draw ) {
                if( !zone.tiles.contains( p.pos.xy() ) ) {
                    continue;
                }
                draw_zone_overlay( {
                    .renderer = renderer,
                    .rect = tile_rect,
                    .color = zone.color,
                    .overlay_strings = overlay_strings,
                    .alpha = in_selected_zone ? 128 : 64,
                    .draw_label = false
                } );
                selected_drawn = selected_drawn || in_selected_zone;
            }
        }
        if( in_selected_zone && !selected_drawn ) {
            draw_zone_overlay( {
                .renderer = renderer,
                .rect = tile_rect,
                .color = curses_color_to_SDL( c_light_green ),
                .overlay_strings = overlay_strings,
                .alpha = 128,
                .draw_label = false
            } );
        }
    };

    {
        ZoneScopedN( "cata_tiles_draw_queued_points" );
        if( !draw_points.empty() ) {
            for( const auto z : std::views::iota( min_z, center.z() + 1 ) ) {
                auto row_begin = draw_points.begin();
                while( row_begin != draw_points.end() ) {
                    const auto row = row_begin->screen_row;
                    const auto row_end = std::find_if_not( row_begin, draw_points.end(),
                    [row]( const tile_render_info & info ) {
                        return info.screen_row == row;
                    } );
                    const auto row_points = std::ranges::subrange( row_begin, row_end );
                    for( tile_render_info &p : row_points ) {
                        if( p.pos.z() == z ) {
                            draw_terrain( p.pos, p.ll, p.height_3d, p.invisible, center.z() - p.pos.z() );
                            draw_zone_overlay_for( p );
                        }
                    }
                    for( tile_render_info &p : row_points ) {
                        if( p.pos.z() == z ) {
                            for( const auto f : base_drawing_layers ) {
                                ( this->*f )( p.pos, p.ll, p.height_3d, p.invisible, center.z() - p.pos.z() );
                            }
                        }
                    }
                    const auto &ch = here.access_cache( z );
                    for( tile_render_info &p : row_points ) {
                        if( p.pos.z() > z ) {
                            continue;
                        }
                        for( const zlevel_layer &f : zlevel_drawing_layers ) {
                            if( here.inbounds( p.pos ) && z != p.pos.z() ) {
                                const auto z_ll = ch.inbounds( { p.pos.x(), p.pos.y() } )
                                                  ? ch.visibility_cache[ch.idx( p.pos.x(), p.pos.y() )]
                                                  : lit_level::BLANK;
                                if( !f.hide_unseen || z_ll != lit_level::BLANK ) {
                                    const bool ( invis )[5] = {false, false, false, false, false};
                                    ( this->*( f.function ) )( { p.pos.xy(), z}, z_ll, p.height_3d, invis, center.z() - z );
                                }
                            } else {
                                ( this->*( f.function ) )( { p.pos.xy(), z}, p.ll, p.height_3d, p.invisible, center.z() - z );
                            }
                        }
                    }
                    row_begin = row_end;
                }
            }
        }
    }

    {
        ZoneScopedN( "cata_tiles_draw_final_layers" );
        for( tile_render_info &p : draw_points ) {
            for( const auto f : final_drawing_layers ) {
                ( this->*f )( p.pos, p.ll, p.height_3d, p.invisible, 0 );
            }
        }

        // display number of monsters to spawn in mapgen preview
        for( const tile_render_info &p : draw_points ) {
            const auto mon_override = monster_override.find( p.pos );
            if( mon_override != monster_override.end() ) {
                const int count = std::get<1>( mon_override->second );
                const bool more = std::get<2>( mon_override->second );
                if( count > 1 || more ) {
                    std::string text = "x" + std::to_string( count );
                    if( more ) {
                        text += "+";
                    }
                    overlay_strings.emplace( player_to_screen( p.pos.xy() ) + point( tile_width / 2, 0 ),
                                             formatted_text( text, catacurses::red, direction::NORTH ) );
                }
            }
        }
    }
    // tile overrides are already drawn in the previous code
    void_radiation_override();
    void_terrain_override();
    void_furniture_override();
    void_graffiti_override();
    void_trap_override();
    void_field_override();
    void_item_override();
    void_vpart_override();
    void_draw_below_override();
    void_monster_override();

    const auto memorize_live_terrain = [&]( const tripoint_bub_ms & p,
    const bool( &invisible )[5] ) {
        ZoneScopedN( "memorize_live_terrain" );
        if( invisible[0] ) {
            return;
        }
        const auto &t = here.ter( p );
        if( !t ) {
            return;
        }
        auto subtile = 0;
        auto rotation = 0;
        auto connect_group = 0;
        if( t.obj().connects( connect_group ) ) {
            get_connect_values( p, subtile, rotation, connect_group, {} );
            here.set_memory_seen_cache_dirty( p );
        } else {
            get_terrain_orientation( p, rotation, subtile, {}, invisible );
        }
        const auto &tname = t.id().str();
        if( here.check_seen_cache( p ) ) {
            const auto abs_pos = bub_to_abs( p );
            if( !t->has_flag( TFLAG_NO_MEMORY ) && !t->has_flag( TFLAG_Z_TRANSPARENT ) ) {
                g->u.memorize_tile( abs_pos, tname, subtile, rotation );
                g->u.memorize_terrain_tile( abs_pos, tname, subtile, rotation );
            } else {
                g->u.clear_memorized_tile( abs_pos );
            }
        }
    };

    const auto memorize_live_furniture = [&]( const tripoint_bub_ms & p,
    const bool( &invisible )[5] ) {
        ZoneScopedN( "memorize_live_furniture" );
        if( invisible[0] ) {
            return;
        }
        const auto &f = here.furn( p );
        if( !f ) {
            return;
        }
        const auto neighborhood_ids = std::array{
            static_cast<int>( here.furn( p + point_south ) ),
            static_cast<int>( here.furn( p + point_east ) ),
            static_cast<int>( here.furn( p + point_west ) ),
            static_cast<int>( here.furn( p + point_north ) )
        };
        auto subtile = 0;
        auto rotation = 0;
        auto connect_group = 0;
        if( f.obj().connects( connect_group ) ) {
            get_furn_connect_values( p, subtile, rotation, connect_group, {} );
        } else {
            get_tile_values_with_ter( p, f.to_i(), neighborhood_ids.data(), subtile, rotation );
        }
        if( here.check_seen_cache( p ) ) {
            g->u.memorize_tile( bub_to_abs( p ), f.id().str(), subtile, rotation );
        }
    };

    const auto memorize_live_field = [&]( const tripoint_bub_ms & p,
    const bool( &invisible )[5] ) {
        ZoneScopedN( "memorize_live_field" );
        if( invisible[0] ) {
            return;
        }
        auto field_at = [&]( const tripoint_bub_ms & q, const bool invis ) -> field_type_id {
            std::optional<mapbuffer_abs_tile_view> tile = here.get_tile_view_at( q );
            if( !tile ) { return fd_null; }
            return tile.value().get_field().displayed_field_type();
        };

        const auto &fld = field_at( p, invisible[0] );
        if( !fld->display_field ) {
            return;
        }
        const int neighborhood[4] = {
            static_cast<int>( field_at( p + point_south, invisible[1] ) ),
            static_cast<int>( field_at( p + point_east, invisible[2] ) ),
            static_cast<int>( field_at( p + point_west, invisible[3] ) ),
            static_cast<int>( field_at( p + point_north, invisible[4] ) )
        };

        int subtile = 0;
        int rotation = 0;
        get_tile_values( fld.to_i(), neighborhood, subtile, rotation );

        if( here.check_seen_cache( p ) ) {
            g->u.memorize_tile( bub_to_abs( p ), fld.id().str(), subtile, rotation );
        }
    };

    const auto memorize_live_trap = [&]( const tripoint_bub_ms & p,
    const bool( &invisible )[5] ) {
        ZoneScopedN( "memorize_live_trap" );
        if( invisible[0] ) {
            return;
        }
        const auto &tr = here.tr_at( p );
        const auto &tr_id = tr.loadid;
        if( !tr_id || !tr_id.obj().can_see( p, g->u ) || tr_id == tr_ledge ) {
            return;
        }
        const auto neighborhood_ids = std::array{
            static_cast<int>( here.tr_at( p + point_south ).loadid ),
            static_cast<int>( here.tr_at( p + point_east ).loadid ),
            static_cast<int>( here.tr_at( p + point_west ).loadid ),
            static_cast<int>( here.tr_at( p + point_north ).loadid )
        };
        auto subtile = 0;
        auto rotation = 0;
        get_tile_values( tr_id.to_i(), neighborhood_ids.data(), subtile, rotation );
        if( here.check_seen_cache( p ) ) {
            g->u.memorize_tile( bub_to_abs( p ), tr_id.id().str(), subtile, rotation );
        }
    };

    const auto clear_projected_rope_memory = [&]( const tripoint_bub_ms & p ) {
        if( !here.has_rope_at( p ) ) {
            return;
        }
        const auto veh_pair = here.get_rope_at( p );
        auto *const veh = veh_pair.first;
        const auto veh_part = veh_pair.second;
        const auto veh_z = veh->bub_ms_location().z();
        const auto part = veh->part( veh_part ).info();
        if( veh_z - p.z() <= 0 ) {
            return;
        }
        if( part.ladder_length() >= veh_z - p.z() ) {
            for( const auto z : std::views::iota( p.z() + 1, veh_z + 1 ) ) {
                if( here.ter( tripoint_bub_ms( p.x(), p.y(), z ) ).id().str() != "t_open_air" ) {
                    return;
                }
            }
        }
        const auto &vp_id = veh->part( veh_part ).info().get_id();
        const auto vpname = std::string( "vp_" ) + vp_id.str();
        auto &you = get_avatar();
        const auto abs_pos = bub_to_abs( p );
        if( you.get_memorized_tile( abs_pos ).tile == vpname ) {
            you.clear_memorized_overlay( abs_pos );
        }
    };

    const auto memorize_live_vehicle = [&]( const tripoint_bub_ms & p,
    const bool( &invisible )[5] ) {
        ZoneScopedN( "memorize_live_vehicle" );
        if( invisible[0] ) {
            return;
        }
        const auto vp = here.veh_at( p );
        if( !vp ) {
            clear_projected_rope_memory( p );
            return;
        }
        const auto &veh = vp->vehicle();
        const auto veh_part = vp->part_index();
        auto part_mod = char{ 0 };
        const auto &vp_id = veh.part_id_string( veh_part, false, part_mod );
        const auto subtile = part_mod == 1 ? open_ : part_mod == 2 ? broken : 0;
        const auto rotation = static_cast<int>( std::round( to_degrees( veh.part_display_direction(
                veh_part, false ) ) ) );
        const auto vpname = std::string( "vp_" ) + vp_id.str();
        auto &you = get_avatar();
        const auto abs_pos = bub_to_abs( p );
        if( veh.forward_velocity() ) {
            you.clear_memorized_overlay( abs_pos );
        } else {
            you.memorize_tile( abs_pos, vpname, subtile, rotation );
        }
    };

    {
        ZoneScopedN( "cata_tiles_memorize_offscreen_seen" );
        const auto &_cz = here.access_cache( center.z() );
        const auto full_memory_scan = here.is_memory_seen_cache_dirty_all( center.z() );
        if( full_memory_scan ) {
            build_full_offscreen_memory_scan();
        }
        auto dirty_memory_candidates = std::vector<tripoint_bub_ms> {};
        auto dirty_memory_candidate_set = std::unordered_set<tripoint_bub_ms> {};
        const auto queue_dirty_memory_candidate = [&]( const tripoint_bub_ms & candidate ) {
            if( !here.inbounds( candidate ) || !offscreen_memory_xy( candidate.xy() ) ) {
                return;
            }
            if( dirty_memory_candidate_set.insert( candidate ).second ) {
                dirty_memory_candidates.push_back( candidate );
            }
        };
        if( !full_memory_scan ) {
            for( const auto z : std::views::iota( -OVERMAP_DEPTH, OVERMAP_HEIGHT + 1 ) ) {
                if( here.is_memory_seen_cache_dirty_all( z ) ) {
                    continue;
                }
                for( const tripoint_bub_ms &dirty_point : here.take_memory_seen_cache_dirty_points( z ) ) {
                    queue_dirty_memory_candidate( dirty_point );
                    for( const point &dir : neighborhood ) {
                        queue_dirty_memory_candidate( dirty_point + dir );
                    }
                }
            }
        }
        auto offscreen_scan_count = static_cast<int64_t>( full_memory_scan ?
                                    offscreen_memory_points.size() : dirty_memory_candidates.size() );
        auto offscreen_refresh_count = int64_t{ 0 };
        auto offscreen_dirty_memory_count = int64_t{ 0 };
        auto offscreen_connecting_refresh_count = int64_t{ 0 };
        const auto memorize_offscreen_point = [&]( const tripoint_bub_ms & p,
        const lit_level lighting ) {
            const auto &ch = here.access_cache( p.z() );

            if( apply_vision_effects( p, here.get_visibility( lighting, cache ) ) ) {
                return;
            }
            const auto dirty_memory = here.check_seen_cache( p );
            auto should_refresh_memory = dirty_memory;
            auto connecting_refresh = false;
            if( !should_refresh_memory ) {
                auto connect_group = 0;
                const auto &terrain = here.ter( p );
                const auto adjacent_memory_dirty = std::ranges::any_of( neighborhood, [&]( const point & dir ) {
                    const auto np = p + dir;
                    return here.inbounds( np ) && here.check_seen_cache( np );
                } );
                connecting_refresh = adjacent_memory_dirty && terrain &&
                                     terrain.obj().connects( connect_group );
                should_refresh_memory = connecting_refresh;
            }
            if( !should_refresh_memory ) {
                return;
            }
            ++offscreen_refresh_count;
            offscreen_dirty_memory_count += dirty_memory ? int64_t{ 1 } :
                                            int64_t{ 0 };
            offscreen_connecting_refresh_count += connecting_refresh ? int64_t{ 1 } :
                                                  int64_t{ 0 };
            bool invisible[5];
            invisible[0] = false;
            for( const auto i : std::views::iota( 0, 4 ) ) {
                const auto np = p + neighborhood[i];
                invisible[1 + i] = !here.inbounds( np ) ||
                                   np.y() < min_visible_y || np.y() > max_visible_y ||
                                   np.x() < min_visible_x || np.x() > max_visible_x ||
                                   would_apply_vision_effects( here.get_visibility( ch.visibility_cache[ch.idx( np.x(), np.y() )],
                                           cache ) );
            }
            // Bypass draw calls: these tiles are offscreen and only need map memory refresh.
            memorize_live_terrain( p, invisible );
            if( here.check_seen_cache( p ) ) {
                memorize_live_furniture( p, invisible );
                memorize_live_trap( p, invisible );
                memorize_live_vehicle( p, invisible );
                memorize_live_field( p, invisible );
                here.check_and_set_seen_cache( p );
            }
        };
        const auto memorize_full_scan_point = [&]( const point_bub_ms & mem_p ) {
            ZoneScopedN( "memorize_full_scan_point" );
            const auto mem_x = mem_p.x();
            const auto mem_y = mem_p.y();
            lit_level lighting = _cz.visibility_cache[_cz.idx( mem_x, mem_y )];

            int z = center.z();
            for( ;  z > -OVERMAP_DEPTH; z-- ) {
                const auto low_override = draw_below_override.find( {mem_x, mem_y, z} );
                const bool low_overridden = low_override != draw_below_override.end();
                const auto &_cur = here.access_cache( z );
                const auto &_lower = here.access_cache( z - 1 );
                if( low_overridden ? !low_override->second : ( here.dont_draw_lower_floor( {mem_x, mem_y, z} )
                        || ( lighting != lit_level::BLANK &&
                             _lower.visibility_cache[_lower.idx( mem_x, mem_y )] == lit_level::BLANK ) ) ) {
                    lighting = _cur.visibility_cache[_cur.idx( mem_x, mem_y )];
                    break;
                }
            }

            const tripoint_bub_ms p( mem_x, mem_y, z );

            memorize_offscreen_point( p, lighting );
        };
        //Memorize everything the character just saw even if it wasn't displayed.
        if( full_memory_scan ) {
            for( const point_bub_ms &mem_p : offscreen_memory_points ) {
                memorize_full_scan_point( mem_p );
            }
            here.mark_memory_seen_cache_dirty_all_clean( center.z() );
        } else {
            for( const tripoint_bub_ms &p : dirty_memory_candidates ) {
                const auto &ch = here.access_cache( p.z() );
                memorize_offscreen_point( p, ch.visibility_cache[ch.idx( p.x(), p.y() )] );
            }
        }
        TracyPlot( "Cata Tiles Offscreen Memory Scanned", offscreen_scan_count );
        TracyPlot( "Cata Tiles Offscreen Memory Refreshed", offscreen_refresh_count );
        TracyPlot( "Cata Tiles Offscreen Memory Dirty", offscreen_dirty_memory_count );
        TracyPlot( "Cata Tiles Offscreen Memory Connecting", offscreen_connecting_refresh_count );
    }

    in_animation = do_draw_explosion || do_draw_custom_explosion ||
                   do_draw_bullet || do_draw_hit || do_draw_line ||
                   do_draw_cursor || do_draw_highlight || do_draw_weather ||
                   do_draw_sct || do_draw_zones || do_draw_cone_aoe;

    draw_footsteps_frame( center );
    if( in_animation ) {
        if( do_draw_explosion ) {
            draw_explosion_frame();
        }
        if( do_draw_custom_explosion ) {
            draw_custom_explosion_frame();
        }
        if( do_draw_bullet ) {
            draw_bullet_frame();
        }
        if( do_draw_hit ) {
            draw_hit_frame();
            void_hit();
        }
        if( do_draw_line ) {
            draw_line();
            void_line();
        }
        if( do_draw_weather ) {
            draw_weather_frame();
            void_weather();
        }
        if( do_draw_sct ) {
            draw_sct_frame( overlay_strings );
            void_sct();
        }
        if( do_draw_zones ) {
            void_zones();
        }
        if( do_draw_cursor ) {
            draw_cursor();
            void_cursor();
        }
        if( do_draw_highlight ) {
            draw_highlight();
            void_highlight();
        }
        if( do_draw_cone_aoe ) {
            draw_cone_aoe_frame();
        }
    } else if( g->u.view_offset != tripoint_rel_ms::zero() && !g->u.in_vehicle ) {
        // check to see if player is located at ter
        const tile_search_params tile { "cursor", C_NONE, empty_string, 0, 0 };
        const auto pos = tripoint_bub_ms( g->ter_view_p.xy(), center.z() );
        draw_from_id_string(
            tile, pos, std::nullopt, std::nullopt,
            lit_level::LIT, false, 0, false );
    }
    if( g->u.controlling_vehicle ) {
        if( auto indicator_offset = g->get_veh_dir_indicator_location( true ) ) {
            const tile_search_params tile { "cursor", C_NONE, empty_string, 0, 0 };
            const auto pos = indicator_offset->xy() + tripoint_bub_ms( g->u.bub_pos().x(), g->u.bub_pos().y(),
                             center.z() );
            draw_from_id_string(
                tile, pos, std::nullopt, std::nullopt,
                lit_level::LIT, false, 0, false );
        }
    }
    if( g->remoteveh() ) {
        if( auto indicator_offset = g->get_veh_dir_indicator_location( true ) ) {
            const tile_search_params tile { "cursor", C_NONE, empty_string, 0, 0 };
            const auto pos = indicator_offset->xy() + g->remoteveh()->bub_ms_location();
            draw_from_id_string(
                tile, pos, std::nullopt, std::nullopt,
                lit_level::LIT, false, 0, false );
        }
    }
    if( !g->display_overlay_state( ACTION_DISPLAY_TILES_NO_VFX ) ) {
        if( const std::optional<SDL_Color> overlay_color = get_weather_screen_overlay_color();
            overlay_color ) {
            SetRenderDrawBlendMode( renderer, SDL_BLENDMODE_BLEND );
            geometry->rect( renderer, dest, width, height, *overlay_color );
        }
    }

    const bool draw_submap_grid = g->debug_submap_grid_overlay ||
                                  ( g->is_zones_manager_open() && g->is_zone_submap_grid_overlay_enabled() );

    if( draw_submap_grid && !iso_mode ) {
        point_abs_sm sm_start = project_to<coords::sm>( bub_to_abs( point_bub_ms( min_col,
                                min_row ) + o.raw() ) );
        point_abs_sm sm_end = project_to<coords::sm>( bub_to_abs( point_bub_ms( max_col,
                              max_row ) + o.raw() ) );
        int mapsize = here.getmapsize();
        auto mappos = here.get_abs_sub();
        half_open_rectangle<point> maprect( mappos.raw(), mappos.raw() + point( mapsize,
                                            mapsize ) );

        const auto is_map = [maprect]( const tripoint & p ) {
            if( !maprect.contains( p.xy() ) ) {
                return false;
            }
            return true;
        };

        const auto is_mapbuffer = []( const tripoint_abs_sm & p ) {
            return ACTIVE_MAPBUFFER.is_submap_loaded( p );
        };

        const auto &dim = here.get_bound_dimension();

        constexpr int THICC = 1; // line thickness
        for( int sm_x = sm_start.x(); sm_x <= sm_end.x(); sm_x++ ) {
            for( int sm_y = sm_start.y(); sm_y <= sm_end.y(); sm_y++ ) {
                auto sm_p = point_abs_sm( sm_x, sm_y );
                auto sm_tp = tripoint_abs_sm( sm_x, sm_y, center.z() );
                point p1 = player_to_screen( abs_to_bub( project_to<coords::ms>( sm_p ) ) );
                point p3 = player_to_screen( abs_to_bub( project_to<coords::ms>( sm_p + point_south_east ) ) );
                p3 -= point( THICC, THICC ); // Don't draw over other lines

                // Leave a small gap to indicate omt boundaries
                auto tmp = project_to<coords::sm>( project_to<coords::omt>( sm_tp ) ).xy();
                if( tmp.x() == sm_tp.x() ) {
                    p1.x += 2;
                }
                if( tmp.y() == sm_tp.y() ) {
                    p1.y += 2;
                }

                // Green  = in map grid (reality bubble)
                // Cyan   = actively simulated but not in grid (fire, power cable, etc.)
                // Red    = in MAPBUFFER but not simulated (lazy border / streamer pre-load)
                // Blue   = not loaded
                SDL_Color col;
                if( is_map( sm_tp.raw() ) ) {
                    col = {0, 220, 0, 255};
                } else if( submap_loader.is_simulated( dim, tripoint_abs_sm( sm_tp ) ) ) {
                    col = {0, 180, 180, 255};
                } else if( is_mapbuffer( sm_tp ) ) {
                    col = {220, 0, 0, 255};
                } else {
                    col = {0, 0, 220, 255};
                }

                geometry->vertical_line( renderer, p1, p3.y, THICC, col );
                geometry->vertical_line( renderer, point( p3.x, p1.y ), p3.y, THICC, col );
                geometry->horizontal_line( renderer, p1, p3.x, THICC, col );
                geometry->horizontal_line( renderer, point( p1.x, p3.y ), p3.x, THICC, col );
            }
        }
    }

    if( show_zones_overlay ) {
        for( const zone_render_data &zone : zones_to_draw ) {
            if( zone.name.empty() ) {
                continue;
            }

            if( zone.tiles.empty() ) {
                continue;
            }

            const auto min_x = std::ranges::minmax_element( zone.tiles, {},
            []( const point_bub_ms & p ) { return p.x(); } );
            const auto min_y = std::ranges::minmax_element( zone.tiles, {},
            []( const point_bub_ms & p ) { return p.y(); } );
            const point_bub_ms min_local( min_x.min->x(), min_y.min->y() );
            const point_bub_ms max_local( min_x.max->x(), min_y.max->y() );

            const point screen_tl = player_to_screen( ( min_local + zone_offset.xy() ) );
            const point screen_br = player_to_screen( ( max_local + zone_offset.xy() ) ) +
                                    point( tile_width, tile_height );
            const point center_pt( screen_tl.x + ( screen_br.x - screen_tl.x ) / 2,
                                   screen_tl.y + ( screen_br.y - screen_tl.y ) / 2 );

            overlay_strings.emplace( center_pt,
                                     formatted_text( zone.name, catacurses::white, text_alignment::center ) );
        }
    }

    printErrorIf( !SDL_SetRenderClipRect( renderer.get(), nullptr ),
                  "SDL_SetRenderClipRect failed" );
}

bool cata_tiles::terrain_requires_animation() const
{
    return idle_animations.enabled() && idle_animations.present();
}

void cata_tiles::display_character( const Character &ch, const point_bub_ms &p )
{
    int height_3d = 0;
    draw_entity_with_overlays( ch, tripoint_bub_ms( p, 0 ), lit_level::BRIGHT, height_3d, true );
}

void cata_tiles::draw_minimap( point dest, const tripoint_bub_ms &center, int width, int height )
{
    minimap->draw( SDL_Rect{ dest.x, dest.y, width, height }, center );
}

bool cata_tiles::minimap_requires_animation() const
{
    return minimap->has_animated_elements();
}

void cata_tiles::reset_minimap()
{
    minimap->reset();
}

void cata_tiles::get_window_tile_counts( const int width, const int height, int &columns,
        int &rows ) const
{
    if( tile_iso ) {
        columns = std::ceil( static_cast<double>( width ) / tile_width ) * 2 + 4;
        rows = std::ceil( static_cast<double>( height ) / ( tile_width / 2.0 - 1 ) ) * 2 + 4;
    } else {
        columns = std::ceil( static_cast<double>( width ) / tile_width );
        rows = std::ceil( static_cast<double>( height ) / tile_height );
    }
}

std::optional<tile_lookup_res>
cata_tiles::find_tile_with_season( const std::string &id ) const
{
    const season_type season = season_of_year( calendar::turn );
    return tileset_ptr->find_tile_type_by_season( id, season );
}

template<typename T>
std::optional<tile_lookup_res>
cata_tiles::find_tile_looks_like_by_string_id( const std::string &id, TILE_CATEGORY category,
        const int looks_like_jumps_limit ) const
{
    const string_id<T> s_id( id );
    if( !s_id.is_valid() ) {
        return std::nullopt;
    }
    const T &obj = s_id.obj();
    return find_tile_looks_like( obj.looks_like, category, looks_like_jumps_limit - 1 );
}

auto cata_tiles::find_tile_looks_like( const std::string &id, TILE_CATEGORY category,
                                       const int looks_like_jumps_limit ) const -> std::optional<tile_lookup_res>
{
    if( id.empty() || looks_like_jumps_limit <= 0 ) {
        return std::nullopt;
    }

    // Note on memory management:
    // This method must returns pointers to the objects (std::string *id  and tile_type * tile)
    // that are valid when this metod returns. Ideally they should have the lifetime
    // that is equal or exceeds lifetime of `this` or `this::tileset_ptr`.
    // For example, `id` argument may have shorter lifetime and thus should not be returned!
    // The result of `find_tile_with_season` is OK to be returned, because it's guaranteed to
    // return pointers to the keys and values that are stored inside the `tileset_ptr`.
    const auto tile_with_season = find_tile_with_season( id );
    if( tile_with_season ) {
        return tile_with_season;
    }

    switch( category ) {
        case C_FURNITURE:
            return find_tile_looks_like_by_string_id<furn_t>( id, category, looks_like_jumps_limit );
        case C_TERRAIN:
            return find_tile_looks_like_by_string_id<ter_t>( id, category, looks_like_jumps_limit );
        case C_TRAP:
            return find_tile_looks_like_by_string_id<trap>( id, category, looks_like_jumps_limit );
        case C_FIELD:
            return find_tile_looks_like_by_string_id<field_type>( id, category, looks_like_jumps_limit );
        case C_MONSTER:
            return find_tile_looks_like_by_string_id<mtype>( id, category, looks_like_jumps_limit );
        case C_OVERMAP_TERRAIN: {
            std::optional<tile_lookup_res> ret;
            const oter_type_str_id type_tmp( id );
            if( !type_tmp.is_valid() ) {
                return ret;
            }

            int jump_limit = looks_like_jumps_limit;
            for( const std::string &looks_like : type_tmp.obj().looks_like ) {

                ret = find_tile_looks_like( looks_like, category, jump_limit - 1 );
                if( ret.has_value() ) {
                    return ret;
                }

                jump_limit--;
                if( jump_limit <= 0 ) {
                    return ret;
                }
            }

            return ret;
        }

        case C_VEHICLE_PART: {
            // vehicle parts start with vp_ for their tiles, but not their IDs
            auto base_id = id.substr( 3 );
            const vpart_id base_vpid( base_id );
            if( !base_vpid.is_valid() ) {  // Fixed Fallback
                return find_tile_looks_like( base_id, C_FURNITURE, looks_like_jumps_limit - 1 )
                       .or_else( [ &, this] { return find_tile_looks_like( base_id, C_TERRAIN, looks_like_jumps_limit - 1 ); } );
            }
            return find_tile_looks_like( "vp_" + base_vpid.obj().looks_like, category,
                                         looks_like_jumps_limit - 1 );
        }
        case C_ITEM: {
            itype_id iid = itype_id( id );
            if( !iid.is_valid() ) {
                if( id.starts_with( "corpse_" ) ) {
                    return find_tile_looks_like(
                               itype_corpse.str(), category, looks_like_jumps_limit - 1
                           );
                }
                return std::nullopt;
            }
            return find_tile_looks_like( iid->looks_like.str(), category, looks_like_jumps_limit - 1 );
        }

        case C_BULLET: {
            auto ammo_name = id;
            replace_first( ammo_name, "animation_bullet_", "" );
            auto iid = itype_id( ammo_name );
            if( !iid.is_valid() ) {
                return std::nullopt;
            }
            if( !iid->looks_like.is_empty() ) {
                return find_tile_looks_like( "animation_bullet_" + iid->looks_like.str(), category,
                                             looks_like_jumps_limit - 1 );
            }
            return std::nullopt;
        }

        default:
            return std::nullopt;
    }
}

bool cata_tiles::find_overlay_looks_like( const bool male, const std::string &overlay,
        std::string &draw_id )
{
    bool exists = false;

    std::string looks_like;
    std::string over_type;

    if( overlay.starts_with( "worn_" ) ) {
        looks_like = overlay.substr( 5 );
        over_type = "worn_";
    } else if( overlay.starts_with( "wielded_" ) ) {
        looks_like = overlay.substr( 8 );
        over_type = "wielded_";
    } else {
        looks_like = overlay;
    }

    for( int cnt = 0; cnt < 10 && !looks_like.empty(); cnt++ ) {
        draw_id = ( male ? "overlay_male_" : "overlay_female_" ) + over_type + looks_like;
        if( tileset_ptr->find_tile_type( draw_id ) ) {
            exists = true;
            break;
        }
        draw_id = "overlay_" + over_type + looks_like;
        if( tileset_ptr->find_tile_type( draw_id ) ) {
            exists = true;
            break;
        }
        if( looks_like.starts_with( "mutation_active_" ) ) {
            looks_like = "mutation_" + looks_like.substr( 16 );
            continue;
        }
        itype_id iid = itype_id( looks_like );
        if( !iid.is_valid() ) {
            break;
        }
        looks_like = iid->looks_like.str();
    }
    return exists;
}

bool cata_tiles::draw_from_id_string(
    const tile_search_params &tile, const tripoint_bub_ms &pos,
    const tint_config &bg_tint, const tint_config &fg_tint,
    lit_level ll, bool apply_visual_effects, int overlay_count,
    const bool as_independent_entity, int &height_3d )
{
    // If the ID string does not produce a drawable tile
    // it will revert to the "unknown" tile.
    // The "unknown" tile is one that is highly visible so you kinda can't miss it :D

    // check to make sure that we are drawing within a valid area
    // [0->width|height / tile_width|height]

    half_open_rectangle<point_bub_ms> screen_bounds( o, o + point( screentile_width,
            screentile_height ) );
    if( !as_independent_entity &&
        !tile_iso &&
        !screen_bounds.contains( pos.xy() ) ) {
        return false;
    }

    auto retract = 0;
    if( !as_independent_entity && ( prevent_occlusion_retract || prevent_occlusion_transp ) ) {
        if( prevent_occlusion == 1 ) {
            retract = 100;
        } else if( prevent_occlusion == 2 ) {
            const auto screen_center = point( static_cast<int>( o.x() + screentile_width / 2.0f ),
                                              static_cast<int>( o.y() - 1 + screentile_height / 2.0f ) );
            const auto distance = tile_iso ? rl_dist( o, pos.xy() ) : rl_dist( screen_center, pos.xy().raw() );
            const auto d_min = prevent_occlusion_min_dist > 0.0f ? prevent_occlusion_min_dist :
                               tileset_ptr->get_prevent_occlusion_min_dist();
            const auto d_max = prevent_occlusion_max_dist > 0.0f ? prevent_occlusion_max_dist :
                               tileset_ptr->get_prevent_occlusion_max_dist();
            const auto d_range = d_max - d_min;
            const auto d_slope = d_range <= 0.0f ? 100.0f : 1.0f / d_range;
            const auto distance_factor = ( static_cast<float>( distance ) - d_min ) * d_slope;
            retract = static_cast<int>( 100.0f * ( 1.0f - std::clamp( distance_factor, 0.0f, 1.0f ) ) );
        }
    }

    // Trying to search for tile type
    auto search_result = prevent_occlusion_transp && retract > 0 && tile.category != C_OVERMAP_TERRAIN
                         ? tile_type_search( tile_search_params{ tile.id + "_transparent", tile.category,
                                 tile.subcategory, tile.subtile, tile.rota } )
                         : std::optional<tile_search_result> {};
    if( search_result == std::nullopt ) {
        search_result = tile_type_search( tile );
    }
    if( search_result == std::nullopt ) {
        return false;
    }
    if( !prevent_occlusion_retract ) {
        retract = 0;
    }

    const tile_type *tt = search_result.value().tt;
    std::string found_id = search_result.value().found_id;

    const tile_type &display_tile = *tt;
    // check to see if the display_tile is multitile, and if so if it has the key related to subtile
    if( tile.subtile != -1 && display_tile.multitile ) {
        const auto &display_subtiles = display_tile.available_subtiles;
        const auto end = std::end( display_subtiles );
        if( std::find( begin( display_subtiles ), end, multitile_keys[tile.subtile] ) != end ) {
            // append subtile name to tile and re-find display_tile
            const tile_search_params multi_tile = {
                found_id + "_" + multitile_keys[tile.subtile],
                tile.category, tile.subcategory, -1, tile.rota
            };
            return draw_from_id_string(
                       multi_tile, pos, bg_tint, fg_tint,
                       ll, apply_visual_effects, overlay_count, as_independent_entity, height_3d );
        }
    }

    // translate from player-relative to screen relative tile position
    const auto screen_pos = as_independent_entity ? pos.xy() : point_bub_ms( player_to_screen(
                                pos.xy() ) );

    auto simple_point_hash = []( const auto & p ) {
        return p.x + p.y * 65536;
    };

    // Remove this once the tripoint migration is complete
    auto simple_point_hash_new = []( const auto & p ) {
        return p.x() + p.y() * 65536;
    };

    bool has_variations = display_tile.sprite.fg.size() > 1 || display_tile.sprite.bg.size() > 1;
    bool variations_enabled = !display_tile.animated || idle_animations.enabled();
    // with animated tiles, seed is used for stagger
    bool seed_for_animation = has_variations && variations_enabled && display_tile.animated;
    bool seed_from_map_coords = false;
    int true_rota = tile.rota;

    // seed the PRNG to get a reproducible random int
    // TODO: faster solution here
    unsigned int seed = 0;
    map &here = get_map();
    const auto light_tint = colored_light_tint_for_tile( {
        .here = here,
        .tile = tile,
        .pos = pos,
        .ll = ll,
        .apply_visual_effects = apply_visual_effects,
        .as_independent_entity = as_independent_entity,
        .overlay_count = overlay_count,
        .nv_goggles = nv_goggles_activated,
        .env_goggles = env_goggles_activated,
    } );
    // TODO: determine ways other than category to differentiate more types of sprites
    switch( tile.category ) {
        case C_TERRAIN:
        case C_FIELD:
        case C_LIGHTING:
            // stationary map tiles, seed based on map coordinates
            seed_from_map_coords = true;
            break;
        case C_VEHICLE_PART:
            // vehicle parts, seed based on coordinates within the vehicle
            // TODO: also use some vehicle id, for less predictability
        {
            // new scope for variable declarations
            const auto vp_override = vpart_override.find( pos );
            const bool vp_overridden = vp_override != vpart_override.end();
            if( vp_overridden ) {
                const vpart_id &vp_id = std::get<0>( vp_override->second );
                if( vp_id ) {
                    point mount = std::get<4>( vp_override->second );
                    seed = simple_point_hash( mount );
                }
            } else {
                const optional_vpart_position vp = here.veh_at( tripoint_bub_ms( pos ) );
                if( vp ) {
                    seed = simple_point_hash_new( vp->mount() );
                }
            }

            // convert vehicle 360-degree direction (0=E,45=SE, etc) to 4-way tile
            // rotation (0=N,1=W,etc)
            tileray face = tileray( units::from_degrees( true_rota ) );
            true_rota = 3 - face.dir4();

        }
        break;
        case C_FURNITURE: {
            // If the furniture is not movable, we'll allow seeding by the position
            // since we won't get the behavior that occurs where the tile constantly
            // changes when the player grabs the furniture and drags it, causing the
            // seed to change.
            const furn_str_id fid( found_id );
            if( fid.is_valid() ) {
                const furn_t &f = fid.obj();
                if( !f.is_movable() ) {
                    seed = simple_point_hash_new( bub_to_abs( pos ) );
                }
            }
        }
        break;
        case C_ITEM:
        case C_TRAP:
            if( seed_for_animation ) {
                seed_from_map_coords = true;
            }
            // TODO: come up with ways to make random sprites consistent for these types
            break;
        case C_OVERMAP_TERRAIN:
            seed = simple_point_hash_new( pos );
            break;
        case C_NONE:
        case C_BULLET:
        case C_HIT_ENTITY:
        case C_WEATHER:
            // TODO: come up with ways to make random sprites consistent for these types
            break;
        case C_MONSTER:
            // FIXME: add persistent id to Creature type, instead of using monster pointer address
            if( !monster_override.contains( pos ) ) {
                seed = reinterpret_cast<uintptr_t>( g->critter_at<monster>( tripoint_bub_ms( pos ) ) );
            }
            break;
        default:
            // player
            if( found_id.starts_with( "player_" ) ) {
                seed = g->u.name[0];
                break;
            }
            // NPC
            if( found_id.starts_with( "npc_" ) ) {
                if( npc *const npc_ = g->critter_at<npc>( tripoint_bub_ms( pos ) ) ) {
                    seed = npc_->getID().get_value();
                    break;
                }
            }
    }

    // make sure we aren't going to rotate the tile if it shouldn't be rotated
    if( !display_tile.rotates
        && tile.category != C_NONE
        && tile.category != C_MONSTER
        && tile.category != C_BULLET ) {
        true_rota = 0;
    }

    unsigned int loc_rand = 0;
    // only bother mixing up a hash/random value if the tile has some sprites to randomly pick between
    // or has an idle animation and idle animations are enabled
    if( has_variations && variations_enabled ) {
        if( seed_from_map_coords ) {
            seed = simple_point_hash_new( bub_to_abs( pos ) );
        }
        static const auto rot32 = []( const unsigned int x, const int k ) {
            return ( x << k ) | ( x >> ( 32 - k ) );
        };
        // use a fair mix function to turn the "random" seed into a random int
        // taken from public domain code at http://burtleburtle.net/bob/c/lookup3.c 2015/12/11
        unsigned int a = seed, b = -seed, c = seed * seed;
        c ^= b;
        c -= rot32( b, 14 );
        a ^= c;
        a -= rot32( c, 11 );
        b ^= a;
        b -= rot32( a, 25 );
        c ^= b;
        c -= rot32( b, 16 );
        a ^= c;
        a -= rot32( c, 4 );
        b ^= a;
        b -= rot32( a, 14 );
        c ^= b;
        c -= rot32( b, 24 );
        loc_rand = c;

        // idle tile animations:
        if( display_tile.animated ) {
            idle_animations.mark_present();
            // offset by loc_rand so that everything does not blink at the same time:
            int frame = idle_animations.current_frame() + loc_rand;
            int frames_in_loop = display_tile.sprite.fg.get_weight();
            if( frames_in_loop == 1 ) {
                frames_in_loop = display_tile.sprite.bg.get_weight();
            }
            // loc_rand is actually the weighed index of the selected tile, and
            // for animations the "weight" is the number of frames to show the tile for:
            loc_rand = frame % frames_in_loop;
        }
    }

    //To make first layer of overlays more opaque and easy to distinguish
    overlay_count = overlay_count + ( overlay_count > 0 );
    //Overmap overlays usually have higher counts, so make them less opaque
    const int base_overlay_alpha = tile.category == C_OVERMAP_TERRAIN ? 12 : 24;

    //Let's branch transparent overmaps early if tranparency overlays are enabled
    //Because if tranparency is enabled then backgrounds should not be drawn
    if( tile.category == C_OVERMAP_TERRAIN
        && display_tile.has_om_transparency
        && overmap_transparency ) {
        draw_sprite_at( display_tile, screen_pos, loc_rand, /*fg:*/ true,
                        true_rota, fg_tint, ll, apply_visual_effects,
                        base_overlay_alpha * overlay_count, &height_3d, retract,
                        TILESET_NO_WARP, light_tint );
        return true;
    }

    //draw it!
    draw_tile_at( display_tile, screen_pos, loc_rand, true_rota,
                  bg_tint, fg_tint, ll, apply_visual_effects, height_3d,
                  base_overlay_alpha * overlay_count, retract, light_tint );

    return true;
}

void cata_tiles::draw_om_tile_recursively( const tripoint_abs_omt omp, const std::string &id,
        int rotation, int subtile, int base_z_offset )
{
    const tile_search_params tile { id, C_OVERMAP_TERRAIN, "overmap_terrain", subtile, rotation };
    const auto tt = tile_type_search( tile );
    if( tt == std::nullopt ) {
        return;
    }

    if( tt->tt->has_om_transparency ) {
        //So current tile has transparent pixels, so we need to render below one first
        const tripoint_abs_omt new_pos = omp + tripoint( 0, 0, -1 );
        int new_rotation = 0, new_subtile = 0;
        const std::string new_id = get_omt_id_rotation_and_subtile( new_pos, new_rotation, new_subtile );
        draw_om_tile_recursively( new_pos, new_id, new_rotation, new_subtile, base_z_offset + 1 );
    }

    auto [bgCol, fgCol] = get_overmap_color( ACTIVE_OVERMAP_BUFFER, omp );

    const lit_level ll = ACTIVE_OVERMAP_BUFFER.is_explored( omp ) ? lit_level::LOW : lit_level::LIT;
    draw_from_id_string(
        tile, omp.reinterpret_as<tripoint_bub_ms>(), bgCol, fgCol,
        ll, false, base_z_offset, false );
}

bool cata_tiles::draw_sprite_at( const tile_type &tile, point_bub_ms p,
                                 unsigned int loc_rand, bool is_fg, int rota,
                                 const tint_config &tint, lit_level ll,
                                 bool apply_visual_effects, int overlay_count,
                                 int *height_3d, int retract, size_t warp_hash,
                                 const render_light_tint &light_tint )
{


    const auto &sv_list_sprite = is_fg ? tile.sprite.fg : tile.sprite.bg;
    const auto picked_sprite_list = sv_list_sprite.pick( loc_rand );
    if( !picked_sprite_list ) {
        return true;
    }
    const auto &sprite_list = *picked_sprite_list;
    if( sprite_list.empty() ) {
        return true;
    }

    const auto &sv_list_tint_mask = is_fg ? tile.masks.tint.fg : tile.masks.tint.bg;
    const auto picked_tint_mask_list = sv_list_tint_mask.pick( loc_rand );
    if( !picked_tint_mask_list ) {
        debugmsg( "Failed to load tint mask" );
        return true;
    }
    const auto &tint_mask_list = *picked_tint_mask_list;
    if( tint_mask_list.size() != sprite_list.size() ) {
        debugmsg( "Sprite and mask lists size mismatch" );
        return true;
    }

    /*
     * If single tile:
     *   Don't rotate a background tile
     *   Rotate foreground
     * If multiple tiles:
     *   Don't apply sprite rotation in SDL
     *   2: tiles, tile 0 is N/S, tile 1 is E/W
     *   4: tiles, 0=N, 1=E, 2=S, 3=W
     *   5+ tiles: Animation, should not be used for rotation
     */
    const auto num_sprites = sprite_list.size();
    const auto is_single_sprite = num_sprites == 1;
    constexpr auto rotate_sprite_fg = true;
    const auto rotate_sprite_bg = tile.rotates && !tile.is_multitile_subtile;
    const auto rotate_sprite = is_single_sprite && ( is_fg ? rotate_sprite_fg : rotate_sprite_bg );
    const auto sprite_num = is_single_sprite
                            ? 0
                            : ( rota % num_sprites );

    tint_config effective_tint = tint;

    tileset_fx_type fx_type;
    if( ll == lit_level::MEMORIZED ) {
        fx_type = tileset_fx_type::memory;
    } else if( apply_visual_effects && nv_goggles_activated ) {
        fx_type = ll == lit_level::LOW
                  ? tileset_fx_type::night
                  : tileset_fx_type::overexposed;
    } else if( apply_visual_effects && env_goggles_activated ) {
        fx_type = ll == lit_level::LOW
                  ? tileset_fx_type::enhanced_night
                  : tileset_fx_type::enhanced_overexposed;
    } else if( overlay_count > 0 && static_z_effect ) {
        fx_type = tileset_fx_type::z_overlay;
        effective_tint = {};
    } else if( apply_visual_effects && g->u.is_underwater() ) {
        fx_type = ll == lit_level::LOW
                  ? tileset_fx_type::underwater_dark
                  : tileset_fx_type::underwater;
    } else if( ll == lit_level::LOW ) {
        fx_type = tileset_fx_type::shadow;
    } else {
        fx_type = tileset_fx_type::none;
    }

    const int tile_idx = sprite_list[sprite_num];
    const int mask_idx = tint_mask_list[sprite_num];

    if( tile.flags.contains( flag_TINT_NONE ) ||
        ( is_fg && tile.flags.contains( flag_TINT_NO_FG ) ) ||
        ( !is_fg && tile.flags.contains( flag_TINT_NO_BG ) ) ) {
        effective_tint = {};
    } else if( effective_tint.color == TILESET_NO_COLOR && tile.default_tint.has_value() ) {
        effective_tint.color = tile.default_tint.value();
    }

    // Use active_warp_hash if no explicit warp_hash provided (for character rendering)
    const size_t effective_warp_hash = ( warp_hash == TILESET_NO_WARP ) ? active_warp_hash : warp_hash;

    const auto tile_offset = retract <= 0 ? tile.offset :
                             ( retract >= 100 ? tile.offset_retracted :
                               tile.offset + ( ( tile.offset_retracted - tile.offset ) * retract ) / 100 );

    // Pass warp_hash and tile_offset to get_or_default - UV remapping is now handled there
    const auto [sprite_tex, warp_offset] = tileset_ptr->get_or_default( tile_idx, mask_idx, fx_type,
                                           effective_tint, effective_warp_hash, tile_offset );

    if( !sprite_tex ) {
        return true;
    }

    int width = 0;
    int height = 0;
    std::tie( width, height ) = sprite_tex->dimension();

    const int height_3d_val = height_3d ? *height_3d : 0;

    // Apply warp_offset to destination position
    // warp_offset is in sprite-local coordinates, scale to screen coordinates
    const int warp_offset_screen_x = warp_offset.x * tile_width / tileset_ptr->get_tile_width();
    const int warp_offset_screen_y = warp_offset.y * tile_height / tileset_ptr->get_tile_height();

    SDL_Rect destination;
    destination.x = p.x() + divide_round_down( tile_offset.x * tile_width,
                    tileset_ptr->get_tile_width() ) + warp_offset_screen_x;
    destination.y = p.y() + divide_round_down( ( tile_offset.y - height_3d_val ) * tile_width,
                    tileset_ptr->get_tile_width() ) + warp_offset_screen_y;
    destination.w = width * tile_width * tile.pixelscale / tileset_ptr->get_tile_width();
    destination.h = height * tile_height * tile.pixelscale / tileset_ptr->get_tile_height();

    const auto should_apply_light_tint = light_tint.has_value() &&
                                         ( fx_type == tileset_fx_type::none ||
                                           fx_type == tileset_fx_type::shadow );

    auto render_dynamic_light_tint = [&]( const int rotation, const SDL_FlipMode flip ) {
        uint8_t old_r = 255;
        uint8_t old_g = 255;
        uint8_t old_b = 255;
        uint8_t old_alpha = 255;
        SDL_BlendMode old_blend_mode = SDL_BLENDMODE_BLEND;
        sprite_tex->get_color_mod( &old_r, &old_g, &old_b );
        sprite_tex->get_alpha_mod( &old_alpha );
        sprite_tex->get_blend_mode( &old_blend_mode );

        sprite_tex->set_blend_mode( SDL_BLENDMODE_ADD );
        sprite_tex->set_color_mod( light_tint.color.r, light_tint.color.g, light_tint.color.b );
        sprite_tex->set_alpha_mod( light_tint.alpha );
        const auto ret = sprite_tex->render_copy_ex( renderer, &destination, rotation, nullptr, flip );

        sprite_tex->set_color_mod( old_r, old_g, old_b );
        sprite_tex->set_alpha_mod( old_alpha );
        sprite_tex->set_blend_mode( old_blend_mode );
        return ret;
    };

    auto render = [&]( const int rotation, const SDL_FlipMode flip ) {
        int ret = 0;

        // UV warping is now handled in get_or_default, so we just render normally
        sprite_tex->set_alpha_mod( 255 );
        ret = sprite_tex->render_copy_ex( renderer, &destination, rotation, nullptr, flip );
        if( should_apply_light_tint && !render_dynamic_light_tint( rotation, flip ) ) {
            ret = 0;
        }

        if( !static_z_effect && overlay_count > 0 ) {
            const auto [overlay_tex, overlay_warp_offset] =
                tileset_ptr->get_or_default(
                    tile_idx, TILESET_NO_MASK, tileset_fx_type::z_overlay, TILESET_NO_COLOR,
                    effective_warp_hash, tile_offset );
            if( overlay_tex ) {
                overlay_tex->set_alpha_mod( std::min( 192, overlay_count ) );
                overlay_tex->render_copy_ex( renderer, &destination, rotation, nullptr, flip );
                overlay_tex->set_alpha_mod( 255 );
            }
        }
        return ret;
    };

    int ret = 0;
    if( rotate_sprite ) {
        switch( rota ) {
            default:
            case 0:
                // unrotated (and 180, with just two sprites)
                ret = render( 0, SDL_FLIP_NONE );
                break;
            case 1:
                // 90 degrees (and 270, with just two sprites)
                if( !tile_iso ) {
                    // never rotate isometric tiles
                    ret = render( -90, SDL_FLIP_NONE );
                } else {
                    ret = render( 0, SDL_FLIP_NONE );
                }
                break;
            case 2:
                // 180 degrees, implemented with flips instead of rotation
                if( !tile_iso ) {
                    // never flip isometric tiles vertically
                    ret = render( 0, static_cast<SDL_FlipMode>( SDL_FLIP_HORIZONTAL | SDL_FLIP_VERTICAL ) );
                } else {
                    ret = render( 0, SDL_FLIP_NONE );
                }
                break;
            case 3:
                // 270 degrees
                if( !tile_iso ) {
                    // never rotate isometric tiles
                    ret = render( 90, SDL_FLIP_NONE );
                } else {
                    ret = render( 0, SDL_FLIP_NONE );
                }
                break;
            case 4:
                // flip horizontally
                ret = render( 0, SDL_FLIP_HORIZONTAL );
                break;
            case 5:
                // 45 degrees
                if( !tile_iso ) {
                    // never rotate isometric tiles
                    ret = render( 45, SDL_FLIP_NONE );
                } else {
                    ret = render( 0, SDL_FLIP_NONE );
                }
                break;
            case 6:
                // 315 degrees
                if( !tile_iso ) {
                    // never rotate isometric tiles
                    ret = render( -45, SDL_FLIP_NONE );
                } else {
                    ret = render( 0, SDL_FLIP_NONE );
                }
                break;
            case 7:
                // 225 degrees
                if( !tile_iso ) {
                    // never rotate isometric tiles
                    ret = render( -135, SDL_FLIP_NONE );
                } else {
                    ret = render( 0, SDL_FLIP_NONE );
                }
                break;
            case 8:
                // 135 degrees
                if( !tile_iso ) {
                    // never rotate isometric tiles
                    ret = render( 135, SDL_FLIP_NONE );
                } else {
                    ret = render( 0, SDL_FLIP_NONE );
                }
                break;
        }
    } else {
        // don't rotate, same as case 0 above
        ret = render( 0, SDL_FLIP_NONE );
    }

    printErrorIf( !ret, "SDL_RenderTextureRotated() failed" );
    // this reference passes all the way back up the call chain back to
    // cata_tiles::draw() std::vector<tile_render_info> draw_points[].height_3d
    // where we are accumulating the height of every sprite stacked up in a tile
    if( height_3d ) {
        *height_3d += tile.height_3d;
    }
    return true;
}

bool cata_tiles::draw_tile_at( const tile_type &tile, point_bub_ms p,
                               unsigned int loc_rand, int rota,
                               const tint_config &bg_tint,
                               const tint_config &fg_tint, lit_level ll,
                               bool apply_visual_effects, int &height_3d,
                               int overlay_count, int retract,
                               const render_light_tint &light_tint )
{
    ZoneScoped;
    draw_sprite_at( tile, p, loc_rand, /*fg:*/ false, rota, bg_tint, ll,
                    apply_visual_effects, overlay_count, nullptr, retract,
                    TILESET_NO_WARP, light_tint );
    draw_sprite_at( tile, p, loc_rand, /*fg:*/ true, rota, fg_tint, ll,
                    apply_visual_effects, overlay_count, &height_3d, retract,
                    TILESET_NO_WARP, light_tint );
    return true;
}

bool cata_tiles::draw_color_at( const SDL_Color &color, point_bub_ms pos, SDL_BlendMode blend_mode )
{
    SDL_FRect rect{
        float( pos.x() ),
        float( pos.y() ),
        float( tile_width ),
        float( tile_height )
    };

    SDL_BlendMode old_blend_mode;
    GetRenderDrawBlendMode( renderer, old_blend_mode );
    SetRenderDrawBlendMode( renderer, blend_mode );
    SetRenderDrawColor( renderer, color.r, color.g, color.b, color.a );
    RenderFillRect( renderer, &rect );
    SetRenderDrawBlendMode( renderer, old_blend_mode );
    return true;
}

bool cata_tiles::would_apply_vision_effects( const visibility_type visibility ) const
{
    return visibility != VIS_CLEAR;
}

bool cata_tiles::apply_vision_effects( const tripoint_bub_ms &pos,
                                       const visibility_type visibility )
{
    ZoneScoped;
    if( !would_apply_vision_effects( visibility ) ) {
        return false;
    }
    const std::string *light_name = nullptr;
    switch( visibility ) {
        case VIS_HIDDEN: {
            light_name = &STATIC( std::string( "lighting_hidden" ) );
            break;
        }
        case VIS_LIT: {
            light_name = &STATIC( std::string( "lighting_lowlight_light" ) );
            break;
        }
        case VIS_BOOMER: {
            light_name = &STATIC( std::string( "lighting_boomered_light" ) );
            break;
        }
        case VIS_BOOMER_DARK: {
            light_name = &STATIC( std::string( "lighting_boomered_dark" ) );
            break;
        }
        case VIS_DARK: {
            light_name = &STATIC( std::string( "lighting_lowlight_dark" ) );
            break;
        }
        case VIS_CLEAR:
            // should never happen
            break;
    }

    // lighting is never rotated, though, could possibly add in random rotation?
    const tile_search_params tile { *light_name, C_LIGHTING, empty_string, 0, 0 };
    draw_from_id_string(
        tile, pos, std::nullopt, std::nullopt,
        lit_level::LIT, false, 0, false );

    return true;
}

template<typename T>
auto get_map_memory_of_at( const tripoint_bub_ms &p ) -> std::optional<memorized_terrain_tile>
{
    if( !g->u.should_show_map_memory() ) {
        return std::nullopt;
    }

    const memorized_terrain_tile t = g->u.get_memorized_tile( bub_to_abs( p ) );
    if( !string_id<T>( t.tile ).is_valid() ) {
        return std::nullopt;
    }

    return t;
}

template<>
auto get_map_memory_of_at<vpart_info>( const tripoint_bub_ms &p ) ->
std::optional<memorized_terrain_tile>
{
    if( !g->u.should_show_map_memory() ) {
        return std::nullopt;
    }

    const memorized_terrain_tile t = g->u.get_memorized_tile( bub_to_abs( tripoint_bub_ms(
                                         p ) ) );
    if( !t.tile.starts_with( "vp_" ) ) {
        return std::nullopt;
    }

    const auto actual_part = t.tile.substr( 3 );
    if( !string_id<vpart_info>( actual_part ).is_valid() ) {
        return std::nullopt;
    }

    return t;
}

bool cata_tiles::has_memory_at( const tripoint_bub_ms &p )
{
    ZoneScoped;
    if( !g->u.should_show_map_memory() ) {
        return false;
    }

    const auto abs = bub_to_abs( p );
    // Check overlay slot (furniture, vpart, trap) and terrain slot separately,
    // since terrain is now stored in its own slot and may be the only memory present.
    return !g->u.get_memorized_tile( abs ).tile.empty() ||
           !g->u.get_terrain_tile( abs ).tile.empty();
}

auto cata_tiles::get_ter_memory_at( const tripoint_bub_ms &p ) ->
std::optional<memorized_terrain_tile>
{
    ZoneScoped;
    if( !g->u.should_show_map_memory() ) {
        return std::nullopt;
    }
    const memorized_terrain_tile t = g->u.get_terrain_tile( bub_to_abs( tripoint_bub_ms(
                                         p ) ) );
    if( t.tile.empty() ) {
        return std::nullopt;
    }
    return t;
}

auto cata_tiles::get_furn_memory_at( const tripoint_bub_ms &p ) ->
std::optional<memorized_terrain_tile>
{
    ZoneScoped;
    return get_map_memory_of_at<furn_t>( p );
}

auto cata_tiles::get_trap_memory_at( const tripoint_bub_ms &p ) ->
std::optional<memorized_terrain_tile>
{
    ZoneScoped;
    return get_map_memory_of_at<trap>( p );
}

auto cata_tiles::get_field_memory_at( const tripoint_bub_ms &p ) ->
std::optional<memorized_terrain_tile>
{
    ZoneScoped;
    return get_map_memory_of_at<field_type>( p );
}

auto cata_tiles::get_vpart_memory_at( const tripoint_bub_ms &p ) ->
std::optional<memorized_terrain_tile>
{
    ZoneScoped;
    return get_map_memory_of_at<vpart_info>( p );
}

bool cata_tiles::draw_block( const tripoint_bub_ms &p, SDL_Color color, int scale )
{
    ZoneScoped;
    SDL_Rect rect;
    rect.h = tile_width / scale;
    rect.w = tile_height / scale;

    if( tile_iso ) {
        rect.h = ( rect.h * 2 ) / 3;
        rect.w = ( rect.w * 3 ) / 4;
    }
    // translate from player-relative to screen relative tile position
    point screen;
    if( tile_iso ) {
        screen.x = ( ( p.x() - o.x() ) - ( o.y() - p.y() ) + screentile_width - 2 ) * tile_width / 2 +
                   op.x;
        // y uses tile_width because width is definitive for iso tiles
        // tile footprints are half as tall as wide, arbitrarily tall
        screen.y = ( ( p.y() - o.y() ) - ( p.x() - o.x() ) - 4 ) * tile_width / 4 +
                   screentile_height * tile_height / 2 + // TODO: more obvious centering math
                   op.y;
    } else {
        screen.x = ( p.x() - o.x() ) * tile_width + op.x;
        screen.y = ( p.y() - o.y() ) * tile_height + op.y;
    }
    rect.x = screen.x + ( tile_width - rect.w ) / 2;
    rect.y = screen.y + ( tile_height - rect.h ) / 2;
    if( tile_iso ) {
        rect.y += tile_height / 8;
    }

    geometry->rect( renderer, point{ rect.x, rect.y }, rect.w, rect.h, color );
    return true;
}

bool cata_tiles::draw_terrain( const tripoint_bub_ms &p, const lit_level ll, int &height_3d,
                               const bool ( &invisible )[5], int z_drop )
{
    ZoneScoped;
    map &here = get_map();
    const auto override = terrain_override.find( p );
    const bool overridden = override != terrain_override.end();
    bool neighborhood_overridden = overridden;
    if( !neighborhood_overridden ) {
        for( point dir : neighborhood ) {
            if( terrain_override.contains( p + dir ) ) {
                neighborhood_overridden = true;
                break;
            }
        }
    }

    const auto tile = here.get_tile_view_at( p );
    const auto t = tile ? tile->get_ter() : t_null;
    const auto [bgCol, fgCol] = get_terrain_color( t.obj(), here, p );

    // first memorize the actual terrain
    if( t && !invisible[0] ) {
        int subtile = 0;
        int rotation = 0;
        int connect_group = 0;
        if( t.obj().connects( connect_group ) ) {
            get_connect_values( p, subtile, rotation, connect_group, {} );
            // re-memorize previously seen terrain in case new connections have been seen
            here.set_memory_seen_cache_dirty( p );
        } else {
            get_terrain_orientation( p, rotation, subtile, {}, invisible );
            // do something to get other terrain orientation values
        }
        const std::string &tname = t.id().str();
        if( here.check_seen_cache( p ) ) {
            if( !t->has_flag( TFLAG_NO_MEMORY ) && !t->has_flag( TFLAG_Z_TRANSPARENT ) ) {
                g->u.memorize_tile( bub_to_abs( p ), tname, subtile, rotation );
                g->u.memorize_terrain_tile( bub_to_abs( p ), tname, subtile, rotation );
            } else {
                g->u.clear_memorized_tile( bub_to_abs( p ) );
            }
        }
        // draw the actual terrain if there's no override
        if( !neighborhood_overridden ) {
            // Open air is used for holes / sky. Drawing a cyan marker here can bleed through
            // semi-transparent sprites (e.g. explosion smoke) and look like stuck artifacts.
            // If a tileset provides an explicit tile for it, use that; otherwise draw nothing.
            if( t == t_open_air ) {
                if( tileset_ptr && tileset_ptr->find_tile_type( tname ) ) {
                    const auto tile = tile_search_params{ tname, C_TERRAIN, empty_string, 0, 0 };
                    return draw_from_id_string(
                               tile, p, bgCol, fgCol,
                               ll, true, z_drop, false, height_3d );
                }
                return true;
            }

            const auto tile = tile_search_params{ .id = tname, .category = C_TERRAIN, .subcategory = empty_string, .subtile = subtile, .rota = rotation };
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       ll, true, z_drop, false, height_3d );
        }
    }
    if( invisible[0] ? overridden : neighborhood_overridden ) {
        // and then draw the override terrain
        const ter_id &t2 = overridden ? override->second : t;
        if( t2 ) {
            // both the current and neighboring overrides may change the appearance
            // of the tile, so always re-calculate it.
            int subtile = 0;
            int rotation = 0;
            int connect_group = 0;
            if( t2.obj().connects( connect_group ) ) {
                get_connect_values( p, subtile, rotation, connect_group, terrain_override );
            } else {
                get_terrain_orientation( p, rotation, subtile, terrain_override, invisible );
            }
            const std::string &tname = t2.id().str();
            // tile overrides are never memorized
            // tile overrides are always shown with full visibility
            const lit_level lit = overridden ? lit_level::LIT : ll;
            const bool nv = !overridden;
            const tile_search_params tile { tname, C_TERRAIN, empty_string, subtile, rotation };
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       lit, nv, z_drop, false, height_3d );
        }
    } else if( invisible[0] ) {
        // try drawing memory if invisible and not overridden
        const auto ret = get_ter_memory_at( p );
        if( ret.has_value() ) {
            const auto& [tile_id, subtile, rotation] = ret.value();
            const tile_search_params tile { tile_id, C_TERRAIN, empty_string, subtile, rotation };
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       lit_level::MEMORIZED, true, z_drop, false, height_3d );
        }
    }
    return false;
}

bool cata_tiles::draw_furniture( const tripoint_bub_ms &p, const lit_level ll, int &height_3d,
                                 const bool ( &invisible )[5], int z_drop )
{
    ZoneScoped;
    const auto override = furniture_override.find( p );
    const bool overridden = override != furniture_override.end();
    bool neighborhood_overridden = overridden;
    if( !neighborhood_overridden ) {
        for( point dir : neighborhood ) {
            if( furniture_override.contains( p + dir ) ) {
                neighborhood_overridden = true;
                break;
            }
        }
    }

    const map &here = get_map();
    const furn_id &f = here.furn( p );
    const auto [bgCol, fgCol] = get_furniture_color( f.obj(), here, p );

    // first memorize the actual furniture
    if( f && !invisible[0] ) {
        const int neighborhood[4] = {
            static_cast<int>( here.furn( p + point_south ) ),
            static_cast<int>( here.furn( p + point_east ) ),
            static_cast<int>( here.furn( p + point_west ) ),
            static_cast<int>( here.furn( p + point_north ) )
        };
        int subtile = 0;
        int rotation = 0;

        int connect_group = 0;
        if( f.obj().connects( connect_group ) ) {
            get_furn_connect_values( p, subtile, rotation, connect_group, {} );
        } else {
            get_tile_values_with_ter( p, f.to_i(), neighborhood, subtile, rotation );
        }

        const std::string &fname = f.id().str();
        if( here.check_seen_cache( p ) ) {
            g->u.memorize_tile( bub_to_abs( p ), fname, subtile, rotation );
        }
        // draw the actual furniture if there's no override
        if( !neighborhood_overridden ) {
            const tile_search_params tile { fname, C_FURNITURE, empty_string, subtile, rotation};
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       ll, true, z_drop, false, height_3d );
        }
    }
    if( invisible[0] ? overridden : neighborhood_overridden ) {
        // and then draw the override furniture
        const furn_id &f2 = overridden ? override->second : f;
        if( f2 ) {
            // both the current and neighboring overrides may change the appearance
            // of the tile, so always re-calculate it.
            const auto furn = [&]( const tripoint_bub_ms & q, const bool invis ) -> furn_id {
                const auto it = furniture_override.find( q );
                return it != furniture_override.end() ? it->second :
                ( !overridden || !invis ) ? here.furn( tripoint_bub_ms( q ) ) : f_null;
            };
            const int neighborhood[4] = {
                static_cast<int>( furn( p + point_south, invisible[1] ) ),
                static_cast<int>( furn( p + point_east, invisible[2] ) ),
                static_cast<int>( furn( p + point_west, invisible[3] ) ),
                static_cast<int>( furn( p + point_north, invisible[4] ) )
            };
            int subtile = 0;
            int rotation = 0;

            int connect_group = 0;
            if( f.obj().connects( connect_group ) ) {
                get_furn_connect_values( p, subtile, rotation, connect_group, {} );
            } else {
                get_tile_values_with_ter( p, f.to_i(), neighborhood, subtile, rotation );
            }

            get_tile_values( f2.to_i(), neighborhood, subtile, rotation );
            const std::string &fname = f2.id().str();
            // tile overrides are never memorized
            // tile overrides are always shown with full visibility
            const lit_level lit = overridden ? lit_level::LIT : ll;
            const bool nv = !overridden;
            const tile_search_params tile { fname, C_FURNITURE, empty_string, subtile, rotation };
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       lit, nv, z_drop, false, height_3d );
        }
    } else if( invisible[0] ) {
        // try drawing memory if invisible and not overridden
        const auto ret = get_furn_memory_at( p );
        if( ret.has_value() ) {
            const auto& [tile_id, subtile, rotation] = ret.value();
            const tile_search_params tile { tile_id, C_FURNITURE, empty_string, subtile, rotation };
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       lit_level::MEMORIZED, true, z_drop, false, height_3d );
        }
    }
    return false;
}

bool cata_tiles::draw_trap( const tripoint_bub_ms &p, const lit_level ll, int &height_3d,
                            const bool ( &invisible )[5], int z_drop )
{
    ZoneScoped;
    const auto override = trap_override.find( p );
    const bool overridden = override != trap_override.end();
    bool neighborhood_overridden = overridden;
    if( !neighborhood_overridden ) {
        for( point dir : neighborhood ) {
            if( trap_override.contains( p + dir ) ) {
                neighborhood_overridden = true;
                break;
            }
        }
    }

    map &here = get_map();
    auto trap_at = [&]( const tripoint_bub_ms & q ) -> trap {
        std::optional<mapbuffer_abs_tile_view> tile = here.get_tile_view_at( q );
        if( !tile ) { return tr_null.obj(); }
        return tile.value().get_trap_t();
    };

    const trap &tr = trap_at( p );
    const trap_id &tr_id = tr.loadid;
    auto [bgCol, fgCol] = get_trap_color( tr, here, p );

    // first memorize the actual trap
    if( tr_id && !invisible[0] && tr_id.obj().can_see( p, g->u ) ) {
        const int neighborhood[4] = {
            static_cast<int>( trap_at( p + point_south ).loadid ),
            static_cast<int>( trap_at( p + point_east ).loadid ),
            static_cast<int>( trap_at( p + point_west ).loadid ),
            static_cast<int>( trap_at( p + point_north ).loadid )
        };
        int subtile = 0;
        int rotation = 0;
        get_tile_values( tr_id.to_i(), neighborhood, subtile, rotation );
        const std::string trname = tr_id.id().str();
        if( here.check_seen_cache( p ) && tr_id != tr_ledge ) {
            g->u.memorize_tile( bub_to_abs( p ), trname, subtile, rotation );
        }
        // draw the actual trap if there's no override
        if( !neighborhood_overridden ) {
            const tile_search_params tile { trname, C_TRAP, empty_string, subtile, rotation };
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       ll, true, z_drop, false, height_3d );
        }
    }
    if( overridden || ( !invisible[0] && neighborhood_overridden && tr_id.obj().can_see( p, g->u ) ) ) {
        // and then draw the override trap
        const trap_id &tr2 = overridden ? override->second : tr_id;
        if( tr2 ) {
            // both the current and neighboring overrides may change the appearance
            // of the tile, so always re-calculate it.
            const auto tr_at = [&]( const tripoint_bub_ms & q, const bool invis ) -> trap_id {
                const auto it = trap_override.find( q );
                return it != trap_override.end() ? it->second :
                ( !overridden || !invis ) ? trap_at( tripoint_bub_ms( q ) ).loadid : tr_null;
            };
            const int neighborhood[4] = {
                static_cast<int>( tr_at( p + point_south, invisible[1] ) ),
                static_cast<int>( tr_at( p + point_east, invisible[2] ) ),
                static_cast<int>( tr_at( p + point_west, invisible[3] ) ),
                static_cast<int>( tr_at( p + point_north, invisible[4] ) )
            };
            int subtile = 0;
            int rotation = 0;
            get_tile_values( tr2.to_i(), neighborhood, subtile, rotation );
            const std::string &trname = tr2.id().str();
            // tile overrides are never memorized
            // tile overrides are always shown with full visibility
            const lit_level lit = overridden ? lit_level::LIT : ll;
            const bool nv = !overridden;
            const tile_search_params tile { trname, C_TRAP, empty_string, subtile, rotation };
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       lit, nv, z_drop, false, height_3d );
        }
    } else if( invisible[0] ) {
        // try drawing memory if invisible and not overridden
        const auto ret = get_trap_memory_at( p );
        if( ret.has_value() ) {
            const auto& [tile_id, subtile, rotation] = ret.value();
            const tile_search_params tile2 { tile_id, C_TRAP, empty_string, subtile, rotation };
            return draw_from_id_string(
                       tile2, p, bgCol, fgCol,
                       lit_level::MEMORIZED, true, z_drop, false, height_3d );
        }
    }
    return false;
}

bool cata_tiles::draw_graffiti( const tripoint_bub_ms &p, const lit_level ll, int &height_3d,
                                const bool ( &invisible )[5], int z_drop )
{
    ZoneScoped;
    const auto override = graffiti_override.find( p );
    const bool overridden = override != graffiti_override.end();
    if( overridden ? !override->second : ( invisible[0] ||
                                           !get_map().has_graffiti_at( p ) ) ) {
        return false;
    }
    const lit_level lit = overridden ? lit_level::LIT : ll;

    const auto [bgCol, fgCol] = get_graffiti_color( get_map(), p );

    const tile_search_params tile { "graffiti", C_NONE, empty_string, 0, 0 };
    return draw_from_id_string(
               tile, p,  bgCol, fgCol,
               lit, false, z_drop, false, height_3d );
}

bool cata_tiles::draw_field_or_item( const tripoint_bub_ms &p, const lit_level ll, int &height_3d,
                                     const bool ( &invisible )[5], int z_drop )
{
    ZoneScoped;
    if( z_drop > OVERMAP_HEIGHT + OVERMAP_DEPTH ) {
        return false;
    }
    const auto fld_override = field_override.find( p );
    const bool fld_overridden = fld_override != field_override.end();
    map &here = get_map();
    auto field_at = [&]( const tripoint_bub_ms & q, const bool invis ) -> field_type_id {
        const auto it = field_override.find( q );
        if( it != field_override.end() ) { return it->second; }
        if( invis && fld_overridden ) { return fd_null; }
        std::optional<mapbuffer_abs_tile_view> tile = here.get_tile_view_at( q );
        if( !tile ) { return fd_null; }
        return tile.value().get_field().displayed_field_type();
    };

    const field_type_id &fld = fld_overridden ?
                               fld_override->second : field_at( p, invisible[0] );

    bool ret_draw_field = false;
    bool ret_draw_items = false;
    if( ( fld_overridden || !invisible[0] ) && fld.obj().display_field ) {
        const lit_level lit = fld_overridden ? lit_level::LIT : ll;
        const bool nv = !fld_overridden;

        // for rotation information
        const int neighborhood[4] = {
            static_cast<int>( field_at( p + point_south, invisible[1] ) ),
            static_cast<int>( field_at( p + point_east, invisible[2] ) ),
            static_cast<int>( field_at( p + point_west, invisible[3] ) ),
            static_cast<int>( field_at( p + point_north, invisible[4] ) )
        };

        int subtile = 0;
        int rotation = 0;
        get_tile_values( fld.to_i(), neighborhood, subtile, rotation );

        const auto [bgCol, fgCol] = get_field_color( here.field_at( p ), here, p );

        const tile_search_params tile { fld.id().str(), C_FIELD, empty_string, subtile, rotation };
        ret_draw_field = draw_from_id_string(
                             tile, p, bgCol, fgCol,
                             lit, nv, z_drop, false );
        if( here.check_seen_cache( p ) ) {
            g->u.memorize_tile( bub_to_abs( p ), tile.id, subtile, rotation );
        }
    } else if( invisible[0] ) {
        // try drawing memory if invisible and not overridden
        const auto ret = get_field_memory_at( p );
        if( ret.has_value() ) {
            const auto& [tile_id, subtile, rotation] = ret.value();
            const tile_search_params tile { tile_id, C_FIELD, empty_string, subtile, rotation };
            const auto [bgCol, fgCol] = get_field_color( here.field_at( p ), here, p );
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       lit_level::MEMORIZED, true, z_drop, false, height_3d );
        }
    }

    if( fld.obj().display_items ) {
        const auto it_override = item_override.find( p );
        const bool it_overridden = it_override != item_override.end();

        tint_config bgCol;
        tint_config fgCol;

        itype_id it_id;
        mtype_id mon_id;
        bool hilite;
        const itype *it_type;
        if( it_overridden ) {
            it_id = std::get<0>( it_override->second );
            mon_id = std::get<1>( it_override->second );
            hilite = std::get<2>( it_override->second );
            it_type = &*it_id;
        } else if( !invisible[0] && here.sees_some_items( p, g->u ) ) {
            if( here.furn( p ).id() == furn_f_mannequin ) {
                auto draw_mannequin_item = [&]( const item & itm ) {
                    if( itm.has_flag( flag_HIDDEN ) ) {
                        return false;
                    }

                    const auto item_id = itm.typeId().str();
                    auto draw_id = std::string{};
                    const auto found = find_overlay_looks_like( false, "worn_" + item_id, draw_id ) ||
                                       find_overlay_looks_like( false, "wielded_" + item_id, draw_id );
                    if( !found ) {
                        return false;
                    }

                    auto [overlay_bg_col, overlay_fg_col] = get_item_color( itm, here, p );
                    auto overlay_height_3d = height_3d;
                    const tile_search_params tile { draw_id, C_NONE, empty_string, corner, 0 };
                    const auto drawn = draw_from_id_string(
                                           tile, p, overlay_bg_col, overlay_fg_col,
                                           ll, false, z_drop, false, overlay_height_3d );
                    height_3d = std::max( height_3d, overlay_height_3d );
                    return drawn;
                };

                for( const auto *itm : here.i_at( p ) ) {
                    ret_draw_items = draw_mannequin_item( *itm ) || ret_draw_items;
                }
                it_type = nullptr;
                hilite = false;
            } else {
                const maptile &tile = here.maptile_at( p );
                const item &itm = tile.get_uppermost_item();
                const mtype *const mon = itm.get_mtype();
                it_id = itm.typeId();
                mon_id = mon ? mon->id : mtype_id::NULL_ID();
                hilite = tile.get_item_count() > 1;
                it_type = itm.type;

                std::tie( bgCol, fgCol ) = get_item_color( itm, here, p );
            }
        } else {
            it_type = nullptr;
            hilite = false;
        }

        if( it_type && !it_id.is_null() ) {
            const std::string disp_id = it_id == itype_corpse && mon_id
                                        ? "corpse_" + mon_id.str()
                                        : it_id.str();
            const std::string it_category = it_type->get_item_type_string();
            const lit_level lit = it_overridden ? lit_level::LIT : ll;
            const bool nv = !it_overridden;

            const tile_search_params tile { disp_id, C_ITEM, it_category, 0, 0 };
            ret_draw_items = draw_from_id_string(
                                 tile, p, bgCol, fgCol,
                                 lit, nv, z_drop, false, height_3d );
            if( ret_draw_items && hilite ) {
                draw_item_highlight( p );
            }
        }
    }
    return ret_draw_field && ret_draw_items;
}

bool cata_tiles::draw_vpart( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                             const bool ( &invisible )[5], int z_drop )
{
    ZoneScoped;
    const auto override = vpart_override.find( p );
    const bool overridden = override != vpart_override.end();
    map &here = get_map();
    // first memorize the actual vpart
    const optional_vpart_position vp = here.veh_at( p );

    auto [bgCol, fgCol] = get_vpart_color( vp, here, p );

    if( vp && !invisible[0] ) {
        const vehicle &veh = vp->vehicle();
        int veh_part = vp->part_index();

        // Gets the visible part, should work fine once tileset vp_ids are updated to work with the vehicle part json ids
        // get the vpart_id
        char part_mod = 0;
        const Creature *critter = g->critter_at( p, true );
        const auto displayed_part_is_roof_hidden = [&]() {
            const auto displayed_part = vp.part_displayed();
            if( !displayed_part ) {
                return false;
            }
            if( displayed_part->has_feature( VPFLAG_ROOF ) ||
                displayed_part->info().location == "on_roof" ||
                displayed_part->info().has_flag( "NO_ROOF_NEEDED" ) ) {
                return false;
            }
            return veh.roof_at_part( static_cast<int>( displayed_part->part_index() ) ) >= 0;
        };
        const auto use_exterior_surface_lighting = z_drop > 0 && critter == nullptr;
        const auto use_roof_variant = use_exterior_surface_lighting &&
                                      displayed_part_is_roof_hidden();
        const auto roof_lit_level = [&]() {
            if( !use_exterior_surface_lighting ) {
                return ll;
            }
            const auto light_rank = []( const lit_level level ) {
                switch( level ) {
                    case lit_level::BLANK:
                    case lit_level::MEMORIZED:
                        return -1;
                    case lit_level::DARK:
                        return 0;
                    case lit_level::LOW:
                        return 1;
                    case lit_level::BRIGHT_ONLY:
                        return 2;
                    case lit_level::LIT:
                        return 3;
                    case lit_level::BRIGHT:
                        return 4;
                }
                return -1;
            };
            const auto lit_level_for_light = []( const float light ) {
                if( light > LIGHT_SOURCE_BRIGHT ) {
                    return lit_level::BRIGHT;
                }
                if( light > LIGHT_AMBIENT_LIT ) {
                    return lit_level::LIT;
                }
                if( light >= LIGHT_AMBIENT_LOW ) {
                    return lit_level::LOW;
                }
                return lit_level::BLANK;
            };
            auto best = ll;
            const auto use_if_brighter = [&]( const lit_level candidate ) {
                if( light_rank( candidate ) > light_rank( best ) ) {
                    best = candidate;
                }
            };
            const auto sample_level = [&]( const int z, const int x, const int y ) {
                const auto &cache = here.access_cache( z );
                if( cache.inbounds( { x, y } ) ) {
                    use_if_brighter( lit_level_for_light( cache.lm[cache.idx( x, y )] ) );
                }
            };
            sample_level( p.z(), p.x(), p.y() );
            if( p.z() < OVERMAP_HEIGHT ) {
                sample_level( p.z() + 1, p.x(), p.y() );
            }
            return best;
        };
        if( use_roof_variant ) {
            auto res = get_vpart_color( vp, here, p, true );
            bgCol = res.first;
            fgCol = res.second;
        }
        const vpart_id &vp_id = veh.part_id_string( veh_part, use_roof_variant, part_mod );
        const int subtile = part_mod == 1 ? open_ : part_mod == 2 ? broken : 0;
        const auto rotation = static_cast<int>( std::round( to_degrees( veh.part_display_direction(
                veh_part, use_roof_variant ) ) ) );
        const std::string vpname = "vp_" + vp_id.str();
        avatar &you = get_avatar();
        // Always clear while moving — the check_seen_cache gate would miss residual
        // stationary memory once map_memory_seen_cache is set by draw_from_id_string,
        // letting ghost tiles survive until the submap exits the reality bubble.
        // Always memorize while stationary so returning to a previous position
        // after a trip refreshes the tile rather than leaving it blank.
        if( veh.forward_velocity() ) {
            you.clear_memorized_overlay( bub_to_abs( p ) );
        } else {
            you.memorize_tile( bub_to_abs( p ), vpname, subtile, rotation );
        }
        if( !overridden ) {
            const std::optional<vpart_reference> cargopart = vp.part_with_feature( "CARGO", true );
            const bool draw_highlight =
                cargopart && !veh.get_items( cargopart->part_index() ).empty();
            const tile_search_params tile = {vpname, C_VEHICLE_PART, empty_string, subtile, rotation};
            const auto vpart_lit_level = use_exterior_surface_lighting ? roof_lit_level() : ll;
            const bool ret = draw_from_id_string(
                                 tile, p, bgCol, fgCol,
                                 vpart_lit_level, true, z_drop, false, height_3d );
            if( ret && draw_highlight ) {
                draw_item_highlight( p );
            }
            return ret;
        }
    }

    if( overridden ) {
        // and then draw the override vpart
        const vpart_id &vp2 = std::get<0>( override->second );
        if( vp2 ) {
            const char part_mod = std::get<1>( override->second );
            const int subtile = part_mod == 1 ? open_ : part_mod == 2 ? broken : 0;
            const units::angle rotation = std::get<2>( override->second );
            const int draw_highlight = std::get<3>( override->second );
            const std::string vpname = "vp_" + vp2.str();
            // tile overrides are never memorized
            // tile overrides are always shown with full visibility
            const tile_search_params tile = {
                vpname, C_VEHICLE_PART, empty_string, subtile,
                static_cast<int>( std::round( to_degrees( rotation ) ) )
            };

            const bool ret = draw_from_id_string(
                                 tile, p, bgCol, fgCol,
                                 lit_level::LIT, false, z_drop, false, height_3d );
            if( ret && draw_highlight ) {
                draw_item_highlight( p );
            }
            return ret;
        }
    } else if( invisible[0] ) {
        if( vp ) {
            // Vehicle is here but outside FOV — draw it live with memorised lighting so the
            // entire vehicle remains visible (player hand-wavingly "knows" where their vehicle is).
            const vehicle &veh = vp->vehicle();
            const int veh_part = vp->part_index();
            char part_mod = 0;
            const Creature *critter = g->critter_at( p, true );
            const auto displayed_part_is_roof_hidden = [&]() {
                const auto displayed_part = vp.part_displayed();
                if( !displayed_part ) {
                    return false;
                }
                if( displayed_part->has_feature( VPFLAG_ROOF ) ||
                    displayed_part->info().location == "on_roof" ||
                    displayed_part->info().has_flag( "NO_ROOF_NEEDED" ) ) {
                    return false;
                }
                return veh.roof_at_part( static_cast<int>( displayed_part->part_index() ) ) >= 0;
            };
            const auto use_roof_variant = z_drop > 0 && critter == nullptr &&
                                          displayed_part_is_roof_hidden();
            if( use_roof_variant ) {
                auto res = get_vpart_color( vp, here, p, true );
                bgCol = res.first;
                fgCol = res.second;
            }
            const vpart_id &vp_id = veh.part_id_string( veh_part, use_roof_variant, part_mod );
            const int subtile = part_mod == 1 ? open_ : part_mod == 2 ? broken : 0;
            const auto rotation = static_cast<int>( std::round( to_degrees( veh.part_display_direction(
                    veh_part, use_roof_variant ) ) ) );
            const std::string vpname = "vp_" + vp_id.str();
            if( !veh.forward_velocity() ) {
                get_avatar().memorize_tile( bub_to_abs( p ), vpname, subtile, rotation );
            }
            const tile_search_params tile { vpname, C_VEHICLE_PART, empty_string, subtile, rotation };
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       lit_level::MEMORIZED, true, z_drop, false, height_3d );
        }
        // No live vehicle at this position — fall back to map memory so previously-seen
        // tiles are shown as a ghost until they scroll out of range (vehicle moved away).
        const auto ret = get_vpart_memory_at( p );
        if( ret.has_value() ) {
            const auto [tile_id, subtile, rotation] = ret.value();
            const tile_search_params tile { tile_id, C_VEHICLE_PART, empty_string, subtile, rotation };
            return draw_from_id_string(
                       tile, p, bgCol, fgCol,
                       lit_level::MEMORIZED, true, z_drop, false, height_3d );
        }
    } else if( here.has_rope_at( p ) ) {
        if( !is_hanging_rope_visible( here, p ) ) {
            return false;
        }
        auto veh_pair = here.get_rope_at( p );
        vehicle *veh = veh_pair.first;
        int veh_part = veh_pair.second;
        // Gets the visible part, should work fine once tileset vp_ids are updated to work with the vehicle part json ids
        // get the vpart_id
        char part_mod = 0;
        const vpart_id &vp_id = veh->part( veh_part ).info().get_id();
        const int subtile = part_mod == 1 ? open_ : part_mod == 2 ? broken : 0;
        const auto rotation = static_cast<int>( std::round( to_degrees( veh->part_display_direction(
                veh_part ) ) ) );
        const std::string vpname = "vp_" + vp_id.str();
        avatar &you = get_avatar();
        const auto abs_pos = bub_to_abs( p );
        // Projected rope segments are live draws, not persistent vehicle parts.
        if( you.get_memorized_tile( abs_pos ).tile == vpname ) {
            you.clear_memorized_overlay( abs_pos );
        }
        const tile_search_params tile = {vpname, C_VEHICLE_PART, empty_string, subtile, rotation};
        const bool ret = draw_from_id_string(
                             tile, p, bgCol, fgCol,
                             ll, true, z_drop, false, height_3d );
        return ret;

    }
    return false;
}

bool cata_tiles::draw_critter_at( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                                  const bool ( &invisible )[5], int z_drop )
{
    ZoneScoped;
    bool result = false;
    bool is_player;
    bool sees_player;
    Attitude attitude;
    const auto override = monster_override.find( p );
    if( override != monster_override.end() ) {
        const mtype_id id = std::get<0>( override->second );
        if( !id ) {
            return false;
        }
        is_player = false;
        sees_player = false;
        attitude = std::get<3>( override->second );
        const std::string &chosen_id = id.str();
        const std::string &ent_subcategory = id.obj().species.empty() ?
                                             empty_string : id.obj().species.begin()->str();
        const tile_search_params tile = { chosen_id, C_MONSTER, ent_subcategory, corner, 0 };
        result = draw_from_id_string(
                     tile, p, std::nullopt, std::nullopt,
                     lit_level::LIT, false, z_drop, false, height_3d );
    } else {
        const Creature *pcritter = g->critter_at( p, true );
        if( pcritter == nullptr ) {
            return false;
        }
        const Creature &critter = *pcritter;
        enchantment_vision_id special = g->u.sees_with_specials( critter );
        if( !invisible[0] || special != enchantment_vision_id::NULL_ID() ) {
            if( !g->u.sees( critter ) ) {
                if( special != enchantment_vision_id::NULL_ID() ) {
                    // Fall through to normal vision otherwise.
                    // No need to duplicate code
                    if( !special->use_normal_mon_tile() ) {
                        const tile_search_params tile { special->get_mon_tile( critter ), C_NONE, empty_string, 0, 0 };
                        return draw_from_id_string(
                                   tile, p, std::nullopt, std::nullopt,
                                   lit_level::LIT, false, z_drop, false, height_3d );
                    }
                } else if( g->u.sees_with_infrared( critter ) ) {
                    const tile_search_params tile { "infrared_creature", C_NONE, empty_string, 0, 0 };
                    return draw_from_id_string(
                               tile, p, std::nullopt, std::nullopt,
                               lit_level::LIT, false, z_drop, false, height_3d );
                } else {
                    return false;
                }
            }
            result = false;
            sees_player = false;
            is_player = false;
            attitude = Attitude::A_ANY;
            const monster *m = dynamic_cast<const monster *>( &critter );
            if( m != nullptr ) {
                constexpr auto ent_category = C_MONSTER;
                std::string ent_subcategory = empty_string;
                if( !m->type->species.empty() ) {
                    ent_subcategory = m->type->species.begin()->str();
                }
                constexpr int subtile = corner;
                // depending on the toggle flip sprite left or right
                int rot_facing = -1;
                if( m->facing == FD_RIGHT ) {
                    rot_facing = 0;
                } else if( m->facing == FD_LEFT ) {
                    rot_facing = 4;
                }
                if( rot_facing >= 0 ) {
                    const auto ent_name = m->type->id;
                    std::string chosen_id = ent_name.str();
                    if( m->has_effect( effect_ridden ) ) {
                        int pl_under_height = m->type->mountable_pixels_up;
                        if( m->mounted_player ) {
                            draw_entity_with_overlays( *m->mounted_player, p, ll, pl_under_height );
                        }
                        const std::string prefix = "rid_";
                        std::string copy_id = chosen_id;
                        const std::string ridden_id = copy_id.insert( 0, prefix );
                        const tile_type *tt = tileset_ptr->find_tile_type( ridden_id );
                        if( tt ) {
                            chosen_id = ridden_id;
                        }
                    }

                    auto [bgCol, fgCol] = get_monster_color( *m, get_map(), p );
                    if( const auto sprite_id = sprite_override_tile( *m ) ) {
                        chosen_id = *sprite_id;
                        // The colors of this monster do not belong on another sprite.
                        bgCol = {};
                        fgCol = {};
                    }

                    const tile_search_params tile { chosen_id, ent_category, ent_subcategory, subtile, rot_facing };
                    result = draw_from_id_string(
                                 tile, p, bgCol, fgCol,
                                 ll, false, z_drop, false, height_3d );
                    sees_player = m->sees( g->u );
                    attitude = m->attitude_to( g-> u );
                }
            }
            const player *pl = dynamic_cast<const player *>( &critter );
            if( pl != nullptr ) {
                draw_entity_with_overlays( *pl, p, ll, height_3d );
                result = true;
                if( pl->is_player() ) {
                    is_player = true;
                } else {
                    sees_player = pl->sees( g-> u );
                    attitude = pl->attitude_to( g-> u );
                }
            }
        } else {
            // invisible
            if( special.is_valid() && !special.is_null() ) {
                // Fall through to normal vision otherwise.
                // No need to duplicate code
                bool use_normal = special->use_normal_mon_tile();
                if( !use_normal ) {
                    const tile_search_params tile { special->get_mon_tile( critter ), C_NONE, empty_string, 0, 0 };
                    return draw_from_id_string(
                               tile, p, std::nullopt, std::nullopt,
                               lit_level::LIT, false, z_drop, false, height_3d );
                }
            } else if( g->u.sees_with_infrared( critter ) ) {
                const tile_search_params tile { "infrared_creature", C_NONE, empty_string, 0, 0 };
                return draw_from_id_string(
                           tile, p, std::nullopt, std::nullopt,
                           lit_level::LIT, false, z_drop, false, height_3d );
            } else {
                return false;
            }
        }
    }
    if( result && !is_player ) {
        std::string draw_id = "overlay_" + Creature::attitude_raw_string( attitude );
        if( sees_player && !g->u.has_trait( trait_INATTENTIVE ) ) {
            draw_id += "_sees_player";
        }
        if( tileset_ptr->find_tile_type( draw_id ) ) {
            const tile_search_params tile { draw_id, C_NONE, empty_string, 0, 0 };
            draw_from_id_string(
                tile, p, std::nullopt, std::nullopt,
                lit_level::LIT, false, z_drop, false, height_3d );
        }
    }
    return result;

}

bool cata_tiles::draw_zone_mark( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                                 const bool ( &invisible )[5], int z_drop )
{
    ZoneScoped;
    if( invisible[0] ) {
        return false;
    }

    if( !g->is_zones_manager_open() ) {
        return false;
    }

    const zone_manager &mgr = zone_manager::get_manager();
    const auto abs = bub_to_abs( p );
    const auto zone = mgr.get_bottom_zone( abs );

    if( zone && zone->has_options() ) {
        auto option = dynamic_cast<const mark_option *>( &zone->get_options() );

        if( option && !option->get_mark().empty() ) {
            const tile_search_params tile { option->get_mark(), C_NONE, empty_string, 0, 0 };
            return draw_from_id_string(
                       tile, p, std::nullopt, std::nullopt,
                       ll, true, z_drop, false, height_3d );
        }
    }

    return false;
}

bool cata_tiles::draw_zombie_revival_indicators( const tripoint_bub_ms &pos, const lit_level /*ll*/,
        int &/*height_3d*/, const bool ( &invisible )[5], int z_drop )
{
    ZoneScoped;
    map &here = get_map();
    if( tileset_ptr->find_tile_type( ZOMBIE_REVIVAL_INDICATOR ) && !invisible[0] &&
        !item_override.contains( pos ) && here.could_see_items( tripoint_bub_ms( pos ), g->u ) ) {

        const auto tile = here.get_tile_view_at( pos );
        if( !tile ) {
            return false;
        }
        for( auto &i : tile->get_items() ) {
            if( i->is_corpse() ) {
                if( i->can_revive() || ( i->get_mtype()->zombify_into && !i->has_flag( flag_PULPED ) ) ) {
                    const tile_search_params tile { ZOMBIE_REVIVAL_INDICATOR, C_NONE, empty_string, 0, 0 };
                    return draw_from_id_string(
                               tile, pos, std::nullopt, std::nullopt,
                               lit_level::LIT, false, z_drop, false );
                }
            }
        }
    }
    return false;
}

// Check if overlay matches any prefix in the list
// overlay_id is like "wielded_katana", "worn_boots", "mutation_HORNS", etc.
static bool matches_overlay_prefix_list( const std::string &overlay_id,
        const std::vector<std::string> &prefixes )
{
    for( const auto &prefix : prefixes ) {
        if( overlay_id.compare( 0, prefix.size(), prefix ) == 0 ) {
            return true;
        }
    }
    return false;
}

// Determine if a state modifier group applies to a given overlay
static bool group_applies_to_overlay( const state_modifier_group &group,
                                      const std::string &overlay_id,
                                      const std::vector<std::string> &global_whitelist,
                                      const std::vector<std::string> &global_blacklist )
{
    // Per-group filters override global if either list is non-empty
    const bool group_has_filters = !group.whitelist.empty() || !group.blacklist.empty();
    const auto &whitelist = group_has_filters ? group.whitelist : global_whitelist;
    const auto &blacklist = group_has_filters ? group.blacklist : global_blacklist;

    // Blacklist checked first - always excludes
    if( matches_overlay_prefix_list( overlay_id, blacklist ) ) {
        return false;
    }

    // Whitelist only active if non-empty
    if( !whitelist.empty() ) {
        return matches_overlay_prefix_list( overlay_id, whitelist );
    }

    return true;  // No whitelist = applies to all (that passed blacklist)
}

std::tuple<SDL_Surface_Ptr, point> cata_tiles::build_composite_uv_modifier( const Character &ch,
        const int width, const int height, const std::vector<bool> &group_filter )
{
#if !defined(DYNAMIC_ATLAS)
    // UV modifier system requires dynamic atlas for sprite surface access
    ( void )ch;
    ( void )width;
    ( void )height;
    ( void )group_filter;
    return std::make_tuple( nullptr, point_zero );
#else
    const auto &state_modifiers = tileset_ptr->get_state_modifiers();
    if( state_modifiers.empty() ) {
        return std::make_tuple( nullptr, point_zero );
    }

    // If filter provided, check if any groups are enabled
    const bool use_filter = !group_filter.empty();
    if( use_filter ) {
        bool any_enabled = false;
        for( size_t i = 0; i < state_modifiers.size() && i < group_filter.size(); ++i ) {
            if( group_filter[i] ) {
                any_enabled = true;
                break;
            }
        }
        if( !any_enabled ) {
            return std::make_tuple( nullptr, point_zero );
        }
    }

    SDL_Surface_Ptr composite = nullptr;
    point composite_offset = point_zero;
    bool use_offset_mode = true;

    // First pass: determine bounds
    int min_x = 0, min_y = 0, max_x = width, max_y = height;

    for( size_t i = 0; i < state_modifiers.size(); ++i ) {
        // Skip groups not in filter
        if( use_filter && ( i >= group_filter.size() || !group_filter[i] ) ) {
            continue;
        }

        const auto &group = state_modifiers[i];
        std::optional<std::string> current_state = get_character_state_for_group( ch, group.group_id );
        if( !current_state ) {
            continue;
        }

        auto it = group.tiles.find( *current_state );
        if( it == group.tiles.end() || !it->second.fg_sprite ) {
            continue;
        }

        const state_modifier_tile &tile = it->second;
        auto [found, mod_surf, mod_rect] = tileset_ptr->get_sprite_surface( *tile.fg_sprite );
        if( !found || !mod_surf ) {
            continue;
        }

        min_x = std::min( min_x, tile.offset.x );
        min_y = std::min( min_y, tile.offset.y );
        max_x = std::max( max_x, tile.offset.x + mod_rect.w );
        max_y = std::max( max_y, tile.offset.y + mod_rect.h );
    }

    const int comp_width = max_x - min_x;
    const int comp_height = max_y - min_y;
    composite_offset = point( min_x, min_y );

    // Process modifiers in priority order (index 0 = highest)
    for( size_t i = 0; i < state_modifiers.size(); ++i ) {
        // Skip groups not in filter
        if( use_filter && ( i >= group_filter.size() || !group_filter[i] ) ) {
            continue;
        }

        const auto &group = state_modifiers[i];
        std::optional<std::string> current_state = get_character_state_for_group( ch, group.group_id );
        if( !current_state ) {
            continue;
        }

        auto it = group.tiles.find( *current_state );
        if( it == group.tiles.end() ) {
            continue;
        }

        const state_modifier_tile &tile = it->second;

        // If fg_sprite is null, this state is an identity (no modification).
        // Skip to next group - override_lower only takes effect when we actually
        // apply a UV modification.
        if( !tile.fg_sprite ) {
            continue;
        }

        auto [found, mod_surf, mod_rect] = tileset_ptr->get_sprite_surface( *tile.fg_sprite );
        if( !found || !mod_surf ) {
            // Sprite not found - skip this group, don't let it block others
            continue;
        }

        if( !composite ) {
            use_offset_mode = group.use_offset_mode;
            composite = create_identity_uv_surface( comp_width, comp_height, use_offset_mode );
            if( !composite ) {
                return std::make_tuple( nullptr, point_zero );
            }
        }

        SDL_Surface_Ptr mod_temp = create_surface_32( mod_rect.w, mod_rect.h );
        if( mod_temp ) {
            SDL_SetSurfaceBlendMode( mod_surf, SDL_BLENDMODE_NONE );
            SDL_Rect src_rect = mod_rect;
            SDL_Rect dst_rect = { 0, 0, mod_rect.w, mod_rect.h };
            SDL_BlitSurface( mod_surf, &src_rect, mod_temp.get(), &dst_rect );

            const int dst_x = tile.offset.x - composite_offset.x;
            const int dst_y = tile.offset.y - composite_offset.y;
            chain_uv_modifier_at( composite.get(), mod_temp.get(), use_offset_mode, dst_x, dst_y );
        }

        if( group.override_lower ) {
            break;
        }
    }

    return std::make_tuple( std::move( composite ), composite_offset );
#endif
}

std::tuple<SDL_Surface_Ptr, point> cata_tiles::build_composite_uv_modifier( const Character &ch,
        const int width, const int height )
{
    // No filter = include all groups
    return build_composite_uv_modifier( ch, width, height, {} );
}

auto cata_tiles::sprite_override_tile( const Creature &critter ) const -> std::optional<std::string>
{
    const auto sprite_id = critter.get_value( sprite_override_key );
    if( sprite_id.empty() ) {
        return std::nullopt;
    }
    auto found = find_tile_looks_like( sprite_id, C_MONSTER );
    if( !found ) {
        return std::nullopt;
    }
    // A seasonal variant is found by its base name only, so return that.
    return without_season_suffix( found->id() );
}

void cata_tiles::draw_entity_with_overlays( const Character &ch, const tripoint_bub_ms &p,
        lit_level ll,
        int &height_3d, const bool as_independent_entity )
{
    // A sprite override replaces the body, clothes and weapon, on the map and on the overmap.
    // Character previews keep the real look.
    if( const auto sprite_id = as_independent_entity ? std::nullopt : sprite_override_tile( ch ) ) {
        const tile_search_params tile { *sprite_id, C_MONSTER, empty_string, corner, ch.facing == FD_LEFT ? 4 : 0 };
        draw_from_id_string( tile, p, std::nullopt, std::nullopt, ll, false, 0, false, height_3d );
        return;
    }

    std::string ent_name;

    if( ch.is_npc() ) {
        ent_name = ch.male ? "npc_male" : "npc_female";
    } else {
        ent_name = ch.male ? "player_male" : "player_female";
    }

    const auto &state_modifiers = tileset_ptr->get_state_modifiers();
    const auto &global_whitelist = tileset_ptr->get_global_warp_whitelist();
    const auto &global_blacklist = tileset_ptr->get_global_warp_blacklist();
    const bool use_state_modifiers = get_option<bool>( "STATE_MODIFIERS" ) && !state_modifiers.empty();

    // Cache for warp hashes by group filter signature
    // Maps filter signature (vector<bool>) to registered warp hash
    std::map<std::vector<bool>, size_t> signature_to_hash;

    // Build composite for the base character sprite (not an overlay).
    // Only include groups without a whitelist, since the base sprite won't match any overlay prefix.
    // Groups with only a blacklist still apply (blacklist filters out overlays, not the base).
    size_t base_warp_hash = TILESET_NO_WARP;
    std::vector<bool> base_signature( state_modifiers.size(), false );
    for( size_t i = 0; i < state_modifiers.size(); ++i ) {
        // Base sprite applies if group has no whitelist (whitelist requires matching an overlay prefix)
        base_signature[i] = state_modifiers[i].whitelist.empty();
    }

    if( use_state_modifiers ) {
#if defined(DYNAMIC_ATLAS)
        // Check if any groups apply to the base sprite
        bool any_base_groups = false;
        for( bool applies : base_signature ) {
            if( applies ) {
                any_base_groups = true;
                break;
            }
        }

        if( any_base_groups ) {
            auto [uv_surface, uv_offset] = build_composite_uv_modifier(
                                               ch, tileset_ptr->get_tile_width(), tileset_ptr->get_tile_height(), base_signature );
            if( uv_surface ) {
                // Determine offset mode from the first matching state modifier group
                bool offset_mode = true;
                for( size_t i = 0; i < state_modifiers.size(); ++i ) {
                    if( base_signature[i] ) {
                        auto state = get_character_state_for_group( ch, state_modifiers[i].group_id );
                        if( state && state_modifiers[i].tiles.count( *state ) ) {
                            offset_mode = state_modifiers[i].use_offset_mode;
                            break;
                        }
                    }
                }
                // Register the warp surface with the tileset and get its content hash
                base_warp_hash = tileset_ptr->register_warp_surface(
                                     std::move( uv_surface ), uv_offset, offset_mode );
            }
        }
        signature_to_hash[base_signature] = base_warp_hash;
#endif
    }
    active_warp_hash = base_warp_hash;

    // first draw the character itself(i guess this means a tileset that
    // takes this seriously needs a naked sprite)
    int prev_height_3d = height_3d;


    if( ch.facing == FD_RIGHT || ch.facing == FD_LEFT ) {
        // depending on the toggle flip sprite left or right
        const int rota = ch.facing == FD_RIGHT ? 0 : 4;

        const auto [entity_bgCol, entity_fgCol] = get_character_color( ch, get_map(), p );
        const tile_search_params tile { ent_name, C_NONE, "", corner, rota };
        draw_from_id_string(
            tile, p, entity_bgCol, entity_fgCol,
            ll, false, 0, as_independent_entity, height_3d );
    }

    const auto &m = get_map();
    auto get_overlay_color = [&]<typename T>( T && arg ) {
        using Decayed = std::remove_reference_t<T>;
        using PtrBase = std::remove_const_t<std::remove_pointer_t<Decayed>>;
        if constexpr( std::is_same_v<PtrBase, item> ) {
            return get_item_color( *arg, m, p );
        } else if constexpr( std::is_same_v<PtrBase, effect> ) {
            return get_effect_color( *arg, ch, m, p );
        } else if constexpr( std::is_same_v<PtrBase, bionic> ) {
            return get_bionic_color( *arg, ch, m, p );
        } else if constexpr( std::is_same_v<PtrBase, mutation> ) {
            return get_mutation_color( *arg, ch, m, p );
        } else {
            return color_tint_pair{std::nullopt, std::nullopt};
        }
    };

    auto should_override = [&]<typename T>( T && arg ) {
        auto check = [&]( const mutation & mut ) {
            mutation_branch branch = mut.first.obj();
            for( const std::string &mut_type : branch.types ) {
                auto controller = tileset_ptr->get_tint_controller( mut_type );
                if( !controller.first.empty() ) {
                    return controller.second;
                }
            }
            for( const trait_flag_str_id &mut_flag : branch.flags ) {
                auto controller = tileset_ptr->get_tint_controller( mut_flag.str() );
                if( !controller.first.empty() ) {
                    return controller.second;
                }
            }
            return false;
        };
        using Decayed = std::remove_reference_t<T>;
        using PtrBase = std::remove_const_t<std::remove_pointer_t<Decayed>>;
        if constexpr( std::is_same_v<PtrBase, mutation> ) {
            return check( *arg );
        }
        return false;
    };

    auto is_hair_style = [&]<typename T>( T && arg ) {
        auto check = [&]( const mutation & mut ) {
            if( mut.first.obj().types.contains( "hair_style" ) ) {
                return true;
            }
            return false;
        };
        using Decayed = std::remove_reference_t<T>;
        using PtrBase = std::remove_const_t<std::remove_pointer_t<Decayed>>;
        if constexpr( std::is_same_v<PtrBase, mutation> ) {
            return check( *arg );
        }
        return false;
    };

    // next up, draw all the overlays
    const auto overlays = ch.get_overlay_ids();
    for( const auto &[overlay_id, entry] : overlays ) {
        tint_config overlay_bg_color = std::nullopt;
        tint_config overlay_fg_color = std::nullopt;

        std::string draw_id = overlay_id;
        bool found = false;

        if( !std::visit( should_override, entry ) ) {
            // Legacy hair color injection: try to find a tile with the hair color in the name
            if( std::visit( is_hair_style, entry ) ) {
                for( const trait_id &other_mut : ch.get_mutations() ) {
                    if( !other_mut.obj().types.contains( "hair_color" ) ) {
                        continue;
                    }
                    const std::string color_id = other_mut.str();
                    if( draw_id.find( color_id ) != std::string::npos ) {
                        break;
                    }
                    const size_t hair_pos = draw_id.find( "hair_" );
                    if( hair_pos == std::string::npos ) {
                        continue;
                    }
                    const std::string prefix = draw_id.substr( 0, hair_pos );
                    std::string suffix = draw_id.substr( hair_pos );
                    suffix = suffix.substr( suffix.find( '_' ) );
                    const std::string new_id = prefix + color_id + suffix;
                    // draw_id is set to the resolved tile ID if found
                    found = find_overlay_looks_like( ch.male, new_id, draw_id );
                    break;
                }
            }
        }

        if( !found ) {
            auto pair = std::visit( get_overlay_color, entry );
            overlay_bg_color = pair.first;
            overlay_fg_color = pair.second;
            found = find_overlay_looks_like( ch.male, overlay_id, draw_id );
        }
        if( found ) {
            // Determine which groups apply to this overlay based on filters
            if( use_state_modifiers ) {
#if defined(DYNAMIC_ATLAS)
                std::vector<bool> overlay_signature( state_modifiers.size(), false );
                for( size_t i = 0; i < state_modifiers.size(); ++i ) {
                    overlay_signature[i] = group_applies_to_overlay(
                                               state_modifiers[i], overlay_id, global_whitelist, global_blacklist );
                }

                // Look up or build composite for this signature
                auto it = signature_to_hash.find( overlay_signature );
                if( it != signature_to_hash.end() ) {
                    active_warp_hash = it->second;
                } else {
                    // Check if any groups apply
                    bool any_apply = false;
                    for( bool applies : overlay_signature ) {
                        if( applies ) {
                            any_apply = true;
                            break;
                        }
                    }

                    if( !any_apply ) {
                        active_warp_hash = TILESET_NO_WARP;
                    } else {
                        auto [surf, off] = build_composite_uv_modifier(
                                               ch, tileset_ptr->get_tile_width(),
                                               tileset_ptr->get_tile_height(), overlay_signature );
                        if( surf ) {
                            // Determine offset mode from first matching group in this signature
                            bool offset_mode = true;
                            for( size_t i = 0; i < state_modifiers.size(); ++i ) {
                                if( overlay_signature[i] ) {
                                    auto state = get_character_state_for_group( ch, state_modifiers[i].group_id );
                                    if( state && state_modifiers[i].tiles.count( *state ) ) {
                                        offset_mode = state_modifiers[i].use_offset_mode;
                                        break;
                                    }
                                }
                            }
                            active_warp_hash = tileset_ptr->register_warp_surface(
                                                   std::move( surf ), off, offset_mode );
                        } else {
                            active_warp_hash = TILESET_NO_WARP;
                        }
                    }
                    signature_to_hash[overlay_signature] = active_warp_hash;
                }
#endif
            }

            int overlay_height_3d = prev_height_3d;
            const int rota = ch.facing == FD_RIGHT ? 0 : 4;
            const tile_search_params tile{ draw_id, C_NONE, "", corner, rota };
            draw_from_id_string(
                tile, p, overlay_bg_color, overlay_fg_color,
                ll, false, 0, as_independent_entity, overlay_height_3d );
            // the tallest height-having overlay is the one that counts
            height_3d = std::max( height_3d, overlay_height_3d );
        }
    }

    // Clear the warp state after drawing is complete
    active_warp_hash = TILESET_NO_WARP;
#if defined(DYNAMIC_ATLAS)
    tileset_ptr->clear_warp_cache();
#endif
}

bool cata_tiles::draw_item_highlight( const tripoint_bub_ms &pos )
{
    const tile_search_params tile { ITEM_HIGHLIGHT, C_NONE, empty_string, 0, 0 };
    return draw_from_id_string(
               tile, pos, std::nullopt, std::nullopt,
               lit_level::LIT, false, 0, false );
}

void tileset_loader::ensure_default_item_highlight()
{
    if( ts.find_tile_type( ITEM_HIGHLIGHT ) ) {
        return;
    }
#if defined(DYNAMIC_ATLAS)
    constexpr Uint8 highlight_alpha = 127;

    int index = offset;

    const auto sprite = ts.tileset_atlas->place_sprite( {
        .width = ts.tile_width,
        .height = ts.tile_height,
        .blit = [&]( SDL_Surface * dstSurf, const SDL_Rect * dstRect )
        {
            const auto col = SDL_MapRGBA(
                SDL_GetPixelFormatDetails( sdl_color_pixel_format ), nullptr, 0, 0, 127,
                highlight_alpha );
            SDL_FillSurfaceRect( dstSurf, dstRect, col );
        },
    } );

    ts.tile_ids[ITEM_HIGHLIGHT].sprite.fg.add( std::vector<int>( {index} ), 1 );
    placed_sprites.push_back( { .index = index, .sprite = sprite } );
#else
    const Uint8 highlight_alpha = 127;

    int index = ts.tile_values.size();

    const SDL_Surface_Ptr surface = create_surface_32( ts.tile_width, ts.tile_height );
    assert( surface );
    throwErrorIf( !SDL_FillSurfaceRect( surface.get(), nullptr,
                                        SDL_MapRGBA( SDL_GetPixelFormatDetails( surface->format ), nullptr, 0, 0, 127,
                                                highlight_alpha ) ), "SDL_FillSurfaceRect failed" );
    ts.tile_values.emplace_back( CreateTextureFromSurface( renderer, surface ), SDL_Rect{ 0, 0, ts.tile_width, ts.tile_height } );
    ts.tile_ids[ITEM_HIGHLIGHT].sprite.fg.add( std::vector<int>( {index} ), 1 );
#endif

}

/* Animation Functions */
/* -- Inits */
void cata_tiles::init_explosion( const tripoint_bub_ms &p, int radius, const std::string &name )
{
    do_draw_explosion = true;
    exp_pos = p;
    exp_rad = radius;
    exp_name = name;
}
void cata_tiles::init_custom_explosion_layer( const std::map<tripoint_bub_ms, explosion_tile>
        &layer,
        const std::string &name )
{
    do_draw_custom_explosion = true;
    custom_explosion_layer = layer;
    exp_name = name;
}
void cata_tiles::init_draw_cone_aoe( const tripoint_bub_ms &origin, const one_bucket &layer )
{
    do_draw_cone_aoe = true;
    cone_aoe_origin = origin;
    cone_aoe_layer = layer;
}
void cata_tiles::init_draw_bullet( const tripoint_bub_ms &p, std::string name, int rotation )
{
    do_draw_bullet = true;
    bul_pos.push_back( p );
    bul_id.push_back( std::move( name ) );
    bul_rotation.push_back( rotation );
}
void cata_tiles::init_draw_bullets( const std::vector<tripoint_bub_ms> &ps,
                                    const std::vector<std::string> &names, const std::vector<int> &rotations )
{
    do_draw_bullet = true;
    bul_pos.insert( bul_pos.end(), ps.begin(), ps.end() );
    bul_id.insert( bul_id.end(), names.begin(), names.end() );
    bul_rotation.insert( bul_rotation.end(), rotations.begin(), rotations.end() );
}
void cata_tiles::init_draw_hit( const tripoint_bub_ms &p, std::string name )
{
    do_draw_hit = true;
    hit_pos = p;
    hit_entity_id = std::move( name );
}
void cata_tiles::init_draw_line( const tripoint_bub_ms &p, std::vector<tripoint_bub_ms> trajectory,
                                 std::string name, bool target_line )
{
    do_draw_line = true;
    is_target_line = target_line;
    line_pos = p;
    line_endpoint_id = std::move( name );
    line_trajectory = std::move( trajectory );
}
void cata_tiles::init_draw_cursor( const tripoint_bub_ms &p )
{
    do_draw_cursor = true;
    cursors.emplace_back( p );
}
void cata_tiles::init_draw_highlight( const tripoint_bub_ms &p )
{
    do_draw_highlight = true;
    highlights.emplace_back( p );
}
void cata_tiles::init_draw_weather( weather_printable weather, std::string name )
{
    do_draw_weather = true;
    weather_name = std::move( name );
    anim_weather = std::move( weather );
}
void cata_tiles::init_draw_sct()
{
    do_draw_sct = true;
}
void cata_tiles::init_draw_zones( const zone_draw_options &options )
{
    do_draw_zones = true;
    zone_start = options.start;
    zone_end = options.end;
    zone_offset = options.offset;
    zone_points = options.points;
    zone_point_lookup.clear();
    if( !zone_points.empty() ) {
        std::ranges::for_each( zone_points, [&]( const tripoint_bub_ms & point ) {
            zone_point_lookup.insert( point );
        } );
    }
}
void cata_tiles::init_draw_radiation_override( const tripoint_bub_ms &p, const int rad )
{
    radiation_override.emplace( p, rad );
}
void cata_tiles::init_draw_terrain_override( const tripoint_bub_ms &p, const ter_id &id )
{
    terrain_override.emplace( p, id );
}
void cata_tiles::init_draw_furniture_override( const tripoint_bub_ms &p, const furn_id &id )
{
    furniture_override.emplace( p, id );
}
void cata_tiles::init_draw_graffiti_override( const tripoint_bub_ms &p, const bool has )
{
    graffiti_override.emplace( p, has );
}
void cata_tiles::init_draw_trap_override( const tripoint_bub_ms &p, const trap_id &id )
{
    trap_override.emplace( p, id );
}
void cata_tiles::init_draw_field_override( const tripoint_bub_ms &p, const field_type_id &id )
{
    field_override.emplace( p, id );
}
void cata_tiles::init_draw_item_override( const tripoint_bub_ms &p, const itype_id &id,
        const mtype_id &mid, const bool hilite )
{
    item_override.emplace( p, std::make_tuple( id, mid, hilite ) );
}
void cata_tiles::init_draw_vpart_override( const tripoint_bub_ms &p, const vpart_id &id,
        const int part_mod, const units::angle veh_dir, const bool hilite, point mount )
{
    vpart_override.emplace( p, std::make_tuple( id, part_mod, veh_dir, hilite, mount ) );
}
void cata_tiles::init_draw_below_override( const tripoint_bub_ms &p, const bool draw )
{
    draw_below_override.emplace( p, draw );
}
void cata_tiles::init_draw_monster_override( const tripoint_bub_ms &p, const mtype_id &id,
        const int count,
        const bool more, const Attitude att )
{
    monster_override.emplace( p, std::make_tuple( id, count, more, att ) );
}
/* -- Void Animators */
void cata_tiles::void_explosion()
{
    do_draw_explosion = false;
    exp_pos = {-1, -1, -1};
    exp_rad = -1;
}
void cata_tiles::void_custom_explosion()
{
    do_draw_custom_explosion = false;
    custom_explosion_layer.clear();
}
void cata_tiles::void_bullet()
{
    do_draw_bullet = false;
    bul_pos.clear();
    bul_id.clear();
    bul_rotation.clear();
}
void cata_tiles::void_hit()
{
    do_draw_hit = false;
    hit_pos = { -1, -1, -1 };
    hit_entity_id.clear();
}
void cata_tiles::void_line()
{
    do_draw_line = false;
    is_target_line = false;
    line_pos = { -1, -1, -1 };
    line_endpoint_id.clear();
    line_trajectory.clear();
}
void cata_tiles::void_cursor()
{
    do_draw_cursor = false;
    cursors.clear();
}
void cata_tiles::void_highlight()
{
    do_draw_highlight = false;
    highlights.clear();
}
void cata_tiles::void_weather()
{
    do_draw_weather = false;
    weather_name.clear();
    anim_weather.vdrops.clear();
}
void cata_tiles::void_sct()
{
    do_draw_sct = false;
}
void cata_tiles::void_zones()
{
    do_draw_zones = false;
    zone_points.clear();
    zone_point_lookup.clear();
}
void cata_tiles::void_radiation_override()
{
    radiation_override.clear();
}
void cata_tiles::void_terrain_override()
{
    terrain_override.clear();
}
void cata_tiles::void_furniture_override()
{
    furniture_override.clear();
}
void cata_tiles::void_graffiti_override()
{
    graffiti_override.clear();
}
void cata_tiles::void_trap_override()
{
    trap_override.clear();
}
void cata_tiles::void_field_override()
{
    field_override.clear();
}
void cata_tiles::void_item_override()
{
    item_override.clear();
}
void cata_tiles::void_vpart_override()
{
    vpart_override.clear();
}
void cata_tiles::void_draw_below_override()
{
    draw_below_override.clear();
}
void cata_tiles::void_monster_override()
{
    monster_override.clear();
}
bool cata_tiles::has_draw_override( const tripoint_bub_ms &p ) const
{

    ZoneScoped;
    return radiation_override.contains( p ) ||
           terrain_override.contains( p ) ||
           furniture_override.contains( p ) ||
           graffiti_override.contains( p ) ||
           trap_override.contains( p ) ||
           field_override.contains( p ) ||
           item_override.contains( p ) ||
           vpart_override.contains( p ) ||
           draw_below_override.contains( p ) ||
           monster_override.contains( p );
}
/* -- Animation Renders */
void cata_tiles::draw_explosion_frame()
{
    for( int i = 1; i < exp_rad; ++i ) {
        draw_from_id_string(
        {exp_name, C_NONE, empty_string, corner, 0},
        exp_pos + point( -i, -i ), std::nullopt, std::nullopt,
        lit_level::LIT, true, 0, false );
        draw_from_id_string(
        {exp_name, C_NONE, empty_string, corner, 1},
        exp_pos + point( -i, i ), std::nullopt, std::nullopt,
        lit_level::LIT, true, 0, false );
        draw_from_id_string(
        {exp_name, C_NONE, empty_string, corner, 2},
        exp_pos + point( i, i ), std::nullopt, std::nullopt,
        lit_level::LIT, true, 0, false );
        draw_from_id_string(
        {exp_name, C_NONE, empty_string, corner, 3},
        exp_pos + point( i, -i ), std::nullopt, std::nullopt,
        lit_level::LIT, true, 0, false );

        for( int j = 1 - i; j < 0 + i; j++ ) {
            draw_from_id_string(
            {exp_name, C_NONE, empty_string, edge, 0},
            exp_pos + point( j, -i ), std::nullopt, std::nullopt,
            lit_level::LIT, true, 0, false );
            draw_from_id_string(
            {exp_name, C_NONE, empty_string, edge, 0},
            exp_pos + point( j, i ), std::nullopt, std::nullopt,
            lit_level::LIT, true, 0, false );

            draw_from_id_string(
            {exp_name, C_NONE, empty_string, edge, 1},
            exp_pos + point( -i, j ), std::nullopt, std::nullopt,
            lit_level::LIT, true, 0, false );
            draw_from_id_string(
            {exp_name, C_NONE, empty_string, edge, 1},
            exp_pos + point( i, j ), std::nullopt, std::nullopt,
            lit_level::LIT, true, 0, false );
        }
    }
}

void cata_tiles::draw_custom_explosion_frame()
{
    // TODO: Make the drawing code handle all the missing tiles: <^>v and *
    // TODO: Add more explosion tiles, like "strong explosion", so that it displays more info

    // explosion_weak/explosion_medium/explosion removed from tiles in favor of allowing custom explosion sprites.

    int subtile = 0;
    int rotation = 0;

    for( const auto &pr : custom_explosion_layer ) {
        const explosion_neighbors ngh = pr.second.neighborhood;

        switch( ngh ) {
            case N_NORTH:
            case N_SOUTH:
                subtile = edge;
                rotation = 1;
                break;
            case N_WEST:
            case N_EAST:
                subtile = edge;
                rotation = 0;
                break;
            case N_NORTH | N_SOUTH:
            case N_NORTH | N_SOUTH | N_WEST:
            case N_NORTH | N_SOUTH | N_EAST:
                subtile = edge;
                rotation = 1;
                break;
            case N_WEST | N_EAST:
            case N_WEST | N_EAST | N_NORTH:
            case N_WEST | N_EAST | N_SOUTH:
                subtile = edge;
                rotation = 0;
                break;
            case N_SOUTH | N_EAST:
                subtile = corner;
                rotation = 0;
                break;
            case N_NORTH | N_EAST:
                subtile = corner;
                rotation = 1;
                break;
            case N_NORTH | N_WEST:
                subtile = corner;
                rotation = 2;
                break;
            case N_SOUTH | N_WEST:
                subtile = corner;
                rotation = 3;
                break;
            case N_NO_NEIGHBORS:
                subtile = edge;
                break;
            case N_WEST | N_EAST | N_NORTH | N_SOUTH:
                // Needs some special tile
                subtile = edge;
                break;
        }

        const tripoint_bub_ms &p = pr.first;
        const tile_search_params tile { exp_name, C_NONE, empty_string, subtile, rotation };
        draw_from_id_string(
            tile, p, std::nullopt, std::nullopt,
            lit_level::LIT, true, 0, false );
        // Used to be divided into explosion_weak/explosion_medium/explosion.
    }
}

void cata_tiles::draw_cone_aoe_frame()
{
    // Should probably jsonize for flamethrower, dragon breath etc.
    static const std::array<std::string, 3> sprite_ids = {
        "shot_cone_weak",
        "shot_cone_medium",
        "shot_cone_strong"
    };

    for( const point_with_value &pv : cone_aoe_layer ) {
        const tripoint diff = pv.pt - cone_aoe_origin.raw();
        int rotation = ( sgn( diff.x ) == sgn( diff.y ) ? 1 : 0 );

        size_t intensity = ( pv.val >= 1.0 ) + ( pv.val >= 0.5 );
        const tile_search_params tile { sprite_ids[intensity], C_NONE, empty_string, 0, rotation };
        draw_from_id_string(
            tile, tripoint_bub_ms( pv.pt ), std::nullopt, std::nullopt,
            lit_level::LIT, false, 0, false );
    }
}
void cata_tiles::void_cone_aoe()
{
    do_draw_cone_aoe = true;
    cone_aoe_origin = {-1, -1, -1};
    cone_aoe_layer.clear();
}

void cata_tiles::draw_bullet_frame()
{
    for( size_t i = 0; i < bul_pos.size(); ++i ) {
        const auto tile = tile_search_params{
            .id = bul_id[i],
            .category = C_BULLET,
            .subcategory = empty_string,
            .subtile = 0,
            .rota = bul_rotation[i]
        };
        draw_from_id_string(
            tile, bul_pos[i], std::nullopt, std::nullopt,
            lit_level::LIT, false, 0, false );
    }
}
void cata_tiles::draw_hit_frame()
{
    std::string hit_overlay = "animation_hit";

    draw_from_id_string(
    {hit_entity_id, C_HIT_ENTITY, empty_string, 0, 0},
    hit_pos, std::nullopt, std::nullopt, lit_level::LIT,
    false, 0, false );
    draw_from_id_string(
    {hit_overlay, C_NONE, empty_string, 0, 0}, hit_pos,
    std::nullopt, std::nullopt, lit_level::LIT, false, 0,
    false );
}
void cata_tiles::draw_line()
{
    if( line_trajectory.empty() ) {
        return;
    }
    static const auto line_overlay = std::string{ "animation_line" };
    const auto target_known = avatar_knows_travel_destination( g->u, line_pos ) ||
                              has_memory_at( tripoint_bub_ms( line_pos ) );
    if( should_draw_travel_line_overlay( is_target_line, target_known ) ) {
        for( const auto &p : line_trajectory | std::views::take(
                 static_cast<std::ptrdiff_t>( line_trajectory.size() - 1 ) ) ) {
            draw_from_id_string(
            {line_overlay, C_NONE, empty_string, 0, 0},
            p, std::nullopt, std::nullopt,
            lit_level::LIT, false, 0, false
            );
        }
    }

    draw_from_id_string(
    {line_endpoint_id, C_NONE, empty_string, 0, 0},
    line_trajectory.back(), std::nullopt, std::nullopt,
    lit_level::LIT, false, 0, false
    );
}
void cata_tiles::draw_cursor()
{
    for( const tripoint_bub_ms &p : cursors ) {
        draw_from_id_string(
        {"cursor", C_NONE, empty_string, 0, 0},
        p, std::nullopt, std::nullopt,
        lit_level::LIT, false, 0, false
        );
    }
}
void cata_tiles::draw_highlight()
{
    for( const tripoint_bub_ms &p : highlights ) {
        draw_from_id_string(
        {"highlight", C_NONE, empty_string, 0, 0},
        p, std::nullopt, std::nullopt,
        lit_level::LIT, false, 0, false
        );
    }
}
void cata_tiles::draw_weather_frame()
{

    for( auto &vdrop : anim_weather.vdrops ) {
        // TODO: Z-level awareness if weather ever happens on anything but z-level 0.
        tripoint_bub_ms p( vdrop.first, vdrop.second, 0 );
        if( !tile_iso ) {
            // currently in ASCII screen coordinates
            p = p + o.raw();
        }
        draw_from_id_string(
        {weather_name, C_WEATHER, empty_string, 0, 0},
        p, std::nullopt, std::nullopt,
        lit_level::LIT, true, 0, false
        );
    }
}

void cata_tiles::draw_sct_frame( std::multimap<point, formatted_text> &overlay_strings )
{
    const bool use_font = get_option<bool>( "ANIMATION_SCT_USE_FONT" );

    for( auto iter = SCT.vSCT.begin(); iter != SCT.vSCT.end(); ++iter ) {
        const point_bub_ms iD( iter->getPosX(), iter->getPosY() );
        const int full_text_length = utf8_width( iter->getText() );

        int iOffsetX = 0;
        int iOffsetY = 0;

        for( int j = 0; j < 2; ++j ) {
            std::string sText = iter->getText( ( j == 0 ) ? "first" : "second" );
            int FG = msgtype_to_tilecolor( iter->getMsgType( ( j == 0 ) ? "first" : "second" ),
                                           iter->getStep() >= scrollingcombattext::iMaxSteps / 2 );

            if( use_font ) {
                const auto direction = iter->getDirecton();
                // Compensate for string length offset added at SCT creation
                // (it will be readded using font size and proper encoding later).
                const int direction_offset = ( -displace_XY( direction ).x + 1 ) * full_text_length / 2;

                overlay_strings.emplace(
                    player_to_screen( iD + point( direction_offset, 0 ) ),
                    formatted_text( sText, FG, direction ) );
            } else {
                for( auto &it : sText ) {
                    const std::string generic_id = get_ascii_tile_id( it, FG, -1 );

                    if( tileset_ptr->find_tile_type( generic_id ) ) {
                        draw_from_id_string(
                        {generic_id, C_NONE, empty_string, 0, 0},
                        iD + tripoint_rel_ms( iOffsetX, iOffsetY, g->u.bub_pos().z() ), std::nullopt, std::nullopt,
                        lit_level::LIT, false, 0, false
                        );
                    }

                    if( tile_iso ) {
                        iOffsetY++;
                    }
                    iOffsetX++;
                }
            }
        }
    }
}

void cata_tiles::draw_zones_frame( std::multimap<point, formatted_text> &overlay_strings )
{
    const bool has_custom_points = !zone_points.empty();
    const auto min_local = has_custom_points ?
                           point_bub_ms( std::ranges::min( zone_points, {},
    []( const tripoint_bub_ms & p ) { return p.x(); } ).x(),
    std::ranges::min( zone_points, {},
    []( const tripoint_bub_ms & p ) { return p.y(); } ).y() ) :
        zone_offset.xy() + zone_start.xy();
    const auto max_local = has_custom_points ?
                           point_bub_ms( std::ranges::max( zone_points, {},
    []( const tripoint_bub_ms & p ) { return p.x(); } ).x(),
    std::ranges::max( zone_points, {},
    []( const tripoint_bub_ms & p ) { return p.y(); } ).y() ) :
        zone_offset.xy() + zone_end.xy();
    const tripoint_bub_ms center_local( ( min_local.x() + max_local.x() ) / 2,
                                        ( min_local.y() + max_local.y() ) / 2, get_avatar().bub_pos().z() );
    const auto lookup_local = has_custom_points ?
                              tripoint_bub_ms( zone_points.front().xy(), zone_points.front().z() ) :
                              center_local;

    // get_zone_at expects absolute coordinates
    const zone_data *zone = zone_manager::get_manager().get_zone_at(
                                bub_to_abs( lookup_local ) );

    if( has_custom_points ) {
        if( zone ) {
            overlay_strings.emplace( player_to_screen( center_local.xy() ),
                                     formatted_text( zone->get_name(), catacurses::white,
                                             direction::NORTH ) );
        }
        return;
    }

    const point screen_tl = player_to_screen( min_local );
    const point screen_br = player_to_screen( max_local ) + point( tile_width, tile_height );

    draw_zone_overlay( {
        .renderer = renderer,
        .rect = { screen_tl.x, screen_tl.y, screen_br.x - screen_tl.x, screen_br.y - screen_tl.y },
        .color = zone
        ? curses_color_to_SDL( zone->get_type().obj().color() )
        : curses_color_to_SDL( c_light_green ),
        .overlay_strings = overlay_strings,
        .name = zone ? zone->get_name() : "",
    } );
}

void cata_tiles::draw_footsteps_frame( const tripoint_bub_ms &center )
{
    static const std::string id_footstep = "footstep";
    static const std::string id_footstep_above = "footstep_above";
    static const std::string id_footstep_below = "footstep_below";

    for( const tripoint_bub_ms &pos : sounds::get_footstep_markers() ) {
        if( pos.z() == center.z() ) {
            draw_from_id_string(
            {id_footstep, C_NONE, empty_string, 0, 0},
            pos, std::nullopt, std::nullopt,
            lit_level::LIT, false, 0, false
            );
        } else if( pos.z() > center.z() ) {
            draw_from_id_string(
            {id_footstep_above, C_NONE, empty_string, 0, 0},
            pos, std::nullopt, std::nullopt,
            lit_level::LIT, false, 0, false
            );
        } else {
            draw_from_id_string(
            {id_footstep_below, C_NONE, empty_string, 0, 0},
            pos, std::nullopt, std::nullopt,
            lit_level::LIT, false, 0, false
            );
        }
    }
}
/* END OF ANIMATION FUNCTIONS */

void cata_tiles::init_light()
{
    g->reset_light_level();
}

void cata_tiles::get_terrain_orientation( const tripoint_bub_ms &p, int &rota, int &subtile,
        const std::map<tripoint_bub_ms, ter_id> &ter_override, const bool ( &invisible )[5] )
{
    ZoneScoped;
    map &here = get_map();
    const bool overridden = ter_override.contains( p );
    const auto ter = [&]( const tripoint_bub_ms & q, const bool invis ) -> ter_id {
        const auto override = ter_override.find( q );
        if( override != ter_override.end() ) { return override->second; }
        if( overridden && invis ) { return t_null; }
        std::optional<mapbuffer_abs_tile_view> tile = here.get_tile_view_at( q );
        if( !tile ) { return t_null; }
        return tile.value().get_ter();
    };

    // get terrain at x,y
    const ter_id tid = ter( p, invisible[0] );
    if( tid == t_null ) {
        subtile = 0;
        rota = 0;
        return;
    }

    // get terrain neighborhood
    const ter_id neighborhood[4] = {
        ter( p + point_south, invisible[1] ),
        ter( p + point_east, invisible[2] ),
        ter( p + point_west, invisible[3] ),
        ter( p + point_north, invisible[4] )
    };

    char val = 0;

    // populate connection information
    for( int i = 0; i < 4; ++i ) {
        if( neighborhood[i] == tid ) {
            val += 1 << i;
        }
    }

    get_rotation_and_subtile( val, rota, subtile );
}

void cata_tiles::get_rotation_and_subtile( const char val, int &rotation, int &subtile )
{
    switch( val ) {
        // no connections
        case 0:
            subtile = unconnected;
            rotation = 0;
            break;
        // all connections
        case 15:
            subtile = center;
            rotation = 0;
            break;
        // end pieces
        case 8:
            subtile = end_piece;
            rotation = 2;
            break;
        case 4:
            subtile = end_piece;
            rotation = 3;
            break;
        case 2:
            subtile = end_piece;
            rotation = 1;
            break;
        case 1:
            subtile = end_piece;
            rotation = 0;
            break;
        // edges
        case 9:
            subtile = edge;
            rotation = 0;
            break;
        case 6:
            subtile = edge;
            rotation = 1;
            break;
        // corners
        case 12:
            subtile = corner;
            rotation = 2;
            break;
        case 10:
            subtile = corner;
            rotation = 1;
            break;
        case 3:
            subtile = corner;
            rotation = 0;
            break;
        case 5:
            subtile = corner;
            rotation = 3;
            break;
        // all t_connections
        case 14:
            subtile = t_connection;
            rotation = 2;
            break;
        case 11:
            subtile = t_connection;
            rotation = 1;
            break;
        case 7:
            subtile = t_connection;
            rotation = 0;
            break;
        case 13:
            subtile = t_connection;
            rotation = 3;
            break;
    }
}

void cata_tiles::get_connect_values( const tripoint_bub_ms &p, int &subtile, int &rotation,
                                     const int connect_group, const std::map<tripoint_bub_ms, ter_id> &ter_override )
{
    uint8_t connections = get_map().get_known_connections( p, connect_group,
                          ter_override );
    get_rotation_and_subtile( connections, rotation, subtile );
}

void cata_tiles::get_furn_connect_values( const tripoint_bub_ms &p, int &subtile, int &rotation,
        const int connect_group, const std::map<tripoint_bub_ms,
        furn_id> &furn_override )
{
    uint8_t connections = get_map().get_known_connections_f( p, connect_group,
                          furn_override );
    get_rotation_and_subtile( connections, rotation, subtile );
}

void cata_tiles::get_tile_values( const int t, const int *tn, int &subtile, int &rotation )
{
    bool connects[4];
    char val = 0;
    for( int i = 0; i < 4; ++i ) {
        connects[i] = ( tn[i] == t );
        if( connects[i] ) {
            val += 1 << i;
        }
    }
    get_rotation_and_subtile( val, rotation, subtile );
}

void cata_tiles::get_tile_values_with_ter( const tripoint_bub_ms &p, const int t, const int *tn,
        int &subtile, int &rotation )
{
    get_tile_values( t, tn, subtile, rotation );
    // calculate rotation for unconnected tiles based on surrounding walls
    if( subtile == unconnected ) {
        int val = 0;
        bool use_furniture = false;
        map &here = get_map();

        if( here.has_flag( "ALIGN_WORKBENCH", p ) ) {
            for( int i = 0; i < 4; ++i ) {
                // align to furniture that has the workbench quality
                const auto &pt = p + four_adjacent_offsets[i];
                if( here.has_furn( pt ) && here.furn( pt ).obj().workbench ) {
                    val += 1 << i;
                    use_furniture = true;
                }
            }
        }
        // if still unaligned, try aligning to walls
        if( val == 0 ) {
            for( int i = 0; i < 4; ++i ) {
                const tripoint_bub_ms &pt = p + four_adjacent_offsets[i];
                if( here.has_flag( "WALL", pt ) || here.has_flag( "WINDOW", pt ) ||
                    here.has_flag( "DOOR", pt ) ) {
                    val += 1 << i;
                }
            }
        }

        switch( val ) {
            case 4:    // south wall
            case 14:   // north opening T
                rotation = 2;
                break;
            case 2:    // east wall
            case 6:    // southeast corner
            case 5:    // E/W corridor
            case 7:    // east opening T
                rotation = 1;
                break;
            case 8:    // west wall
            case 12:   // southwest corner
            case 13:   // west opening T
                rotation = 3;
                break;
            case 0:    // no walls
            case 1:    // north wall
            case 3:    // northeast corner
            case 9:    // northwest corner
            case 10:   // N/S corridor
            case 11:   // south opening T
            case 15:   // surrounded
            default:   // just in case
                rotation = 0;
                break;
        };

        //
        if( use_furniture ) {
            rotation = ( rotation + 2 ) % 4;
        }
    }
}

void cata_tiles::do_tile_loading_report( const std::function<void( std::string )> &out )
{
    out( "Loaded tileset: " + get_option<std::string>( "TILES" ) );

    if( !init::is_data_loaded() ) {
        // There's nothing to do anymore without the core data.
        return;
    }

    tile_loading_report<ter_t>( ter_t::count(), C_TERRAIN, out, "" );
    tile_loading_report<furn_t>( furn_t::count(), C_FURNITURE, out, "" );

    std::map<itype_id, const itype *> items;
    for( const itype *e : item_controller->all() ) {
        items.emplace( e->get_id(), e );
    }
    tile_loading_report( items, C_ITEM, out, "" );

    const auto &mtypes = MonsterGenerator::generator().get_all_mtypes();
    lr_generic( mtypes.begin(), mtypes.end(), []( const auto & m ) {
        return m->id.str();
    }, C_MONSTER, out, "" );
    tile_loading_report<vpart_info>( vpart_info::get_all().size(), C_VEHICLE_PART, out, "vp_" );
    tile_loading_report<trap>( trap::count(), C_TRAP, out, "" );
    tile_loading_report<field_type>( field_type::count(), C_FIELD, out, "" );
}

point cata_tiles::player_to_screen( point_bub_ms p ) const
{
    point screen;
    if( tile_iso ) {
        screen.x = ( ( p.x() - o.x() ) - ( o.y() - p.y() ) + screentile_width - 2 ) * tile_width / 2 +
                   op.x;
        // y uses tile_width because width is definitive for iso tiles
        // tile footprints are half as tall as wide, arbitrarily tall
        screen.y = ( ( p.y() - o.y() ) - ( p.x() - o.x() ) - 4 ) * tile_width / 4 +
                   screentile_height * tile_height / 2 + // TODO: more obvious centering math
                   op.y;
    } else {
        screen.x = ( p.x() - o.x() ) * tile_width + op.x;
        screen.y = ( p.y() - o.y() ) * tile_height + op.y;
    }
    return {screen};
}

template<typename Iter, typename Func>
void cata_tiles::lr_generic( Iter begin, Iter end, Func id_func, TILE_CATEGORY category,
                             std::function<void( std::string )> out, const std::string &prefix )
{
    std::string missing_list;
    std::string missing_with_looks_like_list;
    for( ; begin != end; ++begin ) {
        const std::string id_string = id_func( begin );

        if( tileset_ptr->find_tile_type( prefix + id_string ) ) {
            continue;
        }
        auto &list = find_tile_looks_like( id_string, category ) ? missing_with_looks_like_list :
                     missing_list;
        list.append( id_string + " " );
    }
    out( "Missing " + TILE_CATEGORY_IDS[category] + ": " + missing_list );
    out( "Missing " + TILE_CATEGORY_IDS[category] + " (but looks_like tile exists): " +
         missing_with_looks_like_list );
}

template <typename maptype>
void cata_tiles::tile_loading_report( const maptype &tiletypemap, TILE_CATEGORY category,
                                      std::function<void( std::string )> out, const std::string &prefix )
{
    lr_generic( tiletypemap.begin(), tiletypemap.end(),
    []( const decltype( tiletypemap.begin() ) & v ) {
        // c_str works for std::string and for string_id!
        return v->first.c_str();
    }, category, out, prefix );
}

template <typename base_type>
void cata_tiles::tile_loading_report( const size_t count, TILE_CATEGORY category,
                                      std::function<void( std::string )> out, const std::string &prefix )
{
    lr_generic( static_cast<size_t>( 0 ), count,
    []( const size_t i ) {
        return int_id<base_type>( i ).id().str();
    }, category, out, prefix );
}

template <typename arraytype>
void cata_tiles::tile_loading_report( const arraytype &array, int array_length,
                                      TILE_CATEGORY category, std::function<void( std::string )> out, const std::string &prefix )
{
    const auto begin = &( array[0] );
    lr_generic( begin, begin + array_length,
    []( decltype( begin ) const v ) {
        return v->id;
    }, category, out, prefix );
}

std::vector<options_manager::id_and_option> cata_tiles::build_renderer_list()
{
    std::vector<options_manager::id_and_option> renderer_names;
    std::vector<options_manager::id_and_option> default_renderer_names = {
#   if defined(_WIN32)
        { "direct3d", translate_marker( "direct3d" ) },
#   endif
        { "opengl", translate_marker( "opengl" ) },
        { "opengles2", translate_marker( "opengles2" ) },
        { "software", translate_marker( "software" ) },
    };
    const int numRenderDrivers = SDL_GetNumRenderDrivers();
    DebugLog( DL::Info, DC::Main ) << "Number of render drivers on your system: " << numRenderDrivers;
    for( int ii = 0; ii < numRenderDrivers; ii++ ) {
        const char *name = SDL_GetRenderDriver( ii );
        if( !name ) {
            continue;
        }
        DebugLog( DL::Info, DC::Main ) << "Render driver: " << ii << "/" << name;
        // First default renderer name we will put first on the list. We can use it later as default value.
        if( name == default_renderer_names.front().first ) {
            renderer_names.emplace( renderer_names.begin(), default_renderer_names.front() );
        } else {
            renderer_names.emplace_back( name, name );
        }
    }

    return renderer_names.empty() ? default_renderer_names : renderer_names;
}

std::vector<options_manager::id_and_option> cata_tiles::build_display_list()
{
    std::vector<options_manager::id_and_option> display_names;
    std::vector<options_manager::id_and_option> default_display_names = {
        { "0", translate_marker( "Display 0" ) }
    };

    int numdisplays = 0;
    SDL_DisplayID *displays = SDL_GetDisplays( &numdisplays );
    display_names.reserve( numdisplays );
    if( displays ) {
        for( int i = 0; i < numdisplays; i++ ) {
            const char *display_name = SDL_GetDisplayName( displays[i] );
            display_names.emplace_back( std::to_string( i ), std::string( display_name ? display_name : "" ) );
        }
        SDL_free( displays );
    }

    return display_names.empty() ? default_display_names : display_names;
}

#endif // SDL_TILES
