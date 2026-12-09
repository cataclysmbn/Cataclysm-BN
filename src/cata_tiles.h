#pragma once

#include "animation.h"
#include "coordinates.h"
#include "enums.h"
#include "hash_utils.h"
#include "hsv_color.h"
#include "math/line.h"
#include "map/lightmap.h"
#include "map_memory.h"
#include "options.h"
#include "overmap/overmapbuffer.h"
#include "pimpl.h"
#include "sdl/dynamic_atlas.h"
#include "sdl/sdl_geometry.h"
#include "sdl_utils.h"
#include "sdl/sdl_wrappers.h"
#include "type_id.h"
#include "weather/weather.h"
#include "weighted_list.h"
#include "zone_draw_options.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

class Character;
struct char_trait_data;
using mutation = std::pair<const trait_id, char_trait_data>;
class monster;
class JsonObject;
class pixel_minimap;
class field;
class item;
class optional_vpart_position;
class effect;
struct bionic;

extern void set_displaybuffer_rendertarget();

/** Structures */
struct tile_type {
    using sprite_list = weighted_int_list<std::vector<int>>;
    // fg and bg are both a weighted list of lists of sprite IDs
    struct sprite_pair {
        sprite_list fg, bg;
    };

    struct sprite_masks {
        sprite_pair tint;
    };

    sprite_pair sprite;
    sprite_masks masks;
    bool multitile = false;
    bool rotates = false;
    bool animated = false;
    bool has_om_transparency = false;
    bool is_multitile_subtile = false;
    int height_3d = 0;
    point offset = point_zero;
    point offset_retracted = point_zero;
    float pixelscale = 1.0f;

    std::vector<std::string> available_subtiles;
    std::set<flag_id> flags;
    std::optional<SDL_Color> default_tint;
};

/** A single state within a modifier group (e.g., "crouch" within "movement_mode"). */
struct state_modifier_tile {
    std::string state_id;
    std::optional<int> fg_sprite;  // nullopt = identity (no modification)
    point offset;
};

/** A modifier group (e.g., "movement_mode" containing walk/run/crouch). */
struct state_modifier_group {
    std::string group_id;
    bool override_lower = false;   // Skip lower priority groups when active
    bool use_offset_mode = true;   // true = offset mode, false = normalized UV
    std::unordered_map<std::string, state_modifier_tile> tiles;
    std::vector<std::string>
    whitelist;  // Prefix filter: only apply to matching overlays (e.g., "wielded_", "worn_")
    std::vector<std::string> blacklist;  // Prefix filter: never apply to matching overlays
};

// Make sure to change TILE_CATEGORY_IDS if this changes!
enum TILE_CATEGORY {
    C_NONE,
    C_VEHICLE_PART,
    C_TERRAIN,
    C_ITEM,
    C_FURNITURE,
    C_TRAP,
    C_FIELD,
    C_LIGHTING,
    C_MONSTER,
    C_BULLET,
    C_HIT_ENTITY,
    C_WEATHER,
    C_OVERMAP_TERRAIN,
    C_OVERMAP_WEATHER,
    C_OVERMAP_NOTE
};

class tile_lookup_res
{
        // references are stored as pointers to support copy assignment of the class
        const std::string *_id;
        tile_type *_tile;
    public:
        tile_lookup_res( const std::string &id, tile_type &tile ): _id( &id ), _tile( &tile ) {}
        const std::string &id() {
            return *_id;
        }
        tile_type &tile() {
            return *_tile;
        }
};

class texture
{
        friend class dynamic_atlas;
    private:
        SDL_Texture_SharedPtr sdl_texture_ptr;
        SDL_FRect srcrect = { 0, 0, 0, 0 };

    public:
        texture( SDL_Texture_SharedPtr ptr, const SDL_FRect &rect ) : sdl_texture_ptr( ptr ),
            srcrect( rect ) { }
        texture( SDL_Texture_SharedPtr ptr, const SDL_Rect &rect ) : sdl_texture_ptr( ptr ),
            srcrect( { static_cast<float>( rect.x ), static_cast<float>( rect.y ),
                     static_cast<float>( rect.w ), static_cast<float>( rect.h ) } ) { }
        texture() = default;

        /// Returns the width (first) and height (second) of the stored texture.
        std::pair<int, int> dimension() const {
            return std::make_pair( static_cast<int>( srcrect.w ), static_cast<int>( srcrect.h ) );
        }

        /// Interface to @ref SDL_RenderTextureRotated, using this as the texture, and
        /// null as source rectangle (render the whole texture). Other parameters
        /// are simply passed through.
        bool render_copy_ex( const SDL_Renderer_Ptr &renderer, const SDL_FRect *const dstrect,
                             const double angle,
                             const SDL_FPoint *const center, const SDL_FlipMode flip ) const {
            return SDL_RenderTextureRotated( renderer.get(), sdl_texture_ptr.get(), &srcrect, dstrect,
                                             angle, center, flip );
        }

        bool render_copy_ex( const SDL_Renderer_Ptr &renderer, const SDL_Rect *const dstrect,
                             const double angle,
                             const SDL_Point *const center, const SDL_FlipMode flip ) const {
            const std::optional<SDL_FRect> fdst = dstrect
                                                  ? std::optional<SDL_FRect>( SDL_FRect{ float( dstrect->x ), float( dstrect->y ),
                                                          float( dstrect->w ), float( dstrect->h ) } )
                                                  : std::nullopt;
            const std::optional<SDL_FPoint> fcenter = center
                    ? std::optional<SDL_FPoint>( SDL_FPoint{ float( center->x ), float( center->y ) } )
                    : std::nullopt;
            return SDL_RenderTextureRotated( renderer.get(), sdl_texture_ptr.get(), &srcrect,
                                             fdst ? &fdst.value() : nullptr, angle,
                                             fcenter ? &fcenter.value() : nullptr, flip );
        }

        /// Interface to @ref SDL_RenderTexture, using this as the texture
        bool render_copy( const SDL_Renderer_Ptr &renderer, const SDL_FRect *const dstrect ) const {
            return SDL_RenderTexture( renderer.get(), sdl_texture_ptr.get(), &srcrect, dstrect );
        }

        bool render_copy( const SDL_Renderer_Ptr &renderer, const SDL_Rect *const dstrect ) const {
            if( !dstrect ) {
                return SDL_RenderTexture( renderer.get(), sdl_texture_ptr.get(), &srcrect, nullptr );
            }
            const SDL_FRect fdst{ float( dstrect->x ), float( dstrect->y ),
                                  float( dstrect->w ), float( dstrect->h ) };
            return SDL_RenderTexture( renderer.get(), sdl_texture_ptr.get(), &srcrect, &fdst );
        }

        bool get_blend_mode( SDL_BlendMode *mode ) const {
            return SDL_GetTextureBlendMode( sdl_texture_ptr.get(), mode );
        }

        bool set_blend_mode( const SDL_BlendMode mode ) const {
            return SDL_SetTextureBlendMode( sdl_texture_ptr.get(), mode );
        }

        bool get_alpha_mod( uint8_t *mod ) const {
            return SDL_GetTextureAlphaMod( sdl_texture_ptr.get(), mod );
        }

        bool set_alpha_mod( const uint8_t mod ) const {
            return SDL_SetTextureAlphaMod( sdl_texture_ptr.get(), mod );
        }

        bool set_color_mod( const uint8_t r, const uint8_t g, const uint8_t b ) const {
            return SDL_SetTextureColorMod( sdl_texture_ptr.get(), r, g, b );
        }

        int get_color_mod( uint8_t *r, uint8_t *g, uint8_t *b ) const {
            return SDL_GetTextureColorMod( sdl_texture_ptr.get(), r, g, b );
        }
};

enum class tint_blend_mode : uint8_t {
    tint,
    overlay,
    softlight,
    hardlight,
    multiply,
    additive,
    subtract,
    normal,
    screen,
    divide
};

static constexpr tint_blend_mode string_to_tint_blend_mode( const std::string &str )
{
    if( str == "multiply" ) {
        return tint_blend_mode::multiply;
    } else if( str == "overlay" ) {
        return tint_blend_mode::overlay;
    } else if( str == "softlight" ) {
        return tint_blend_mode::softlight;
    } else if( str == "hardlight" ) {
        return tint_blend_mode::hardlight;
    } else if( str == "normal" ) {
        return tint_blend_mode::normal;
    } else if( str == "screen" ) {
        return tint_blend_mode::screen;
    } else if( str == "divide" ) {
        return tint_blend_mode::divide;
    } else if( str == "additive" ) {
        return tint_blend_mode::additive;
    } else if( str == "additive" ) {
        return tint_blend_mode::additive;
    } else if( str == "subtract" ) {
        return tint_blend_mode::subtract;
    }
    return tint_blend_mode::tint;
}

enum class tileset_fx_type {
    none,
    shadow,
    night,
    enhanced_night,
    overexposed,
    enhanced_overexposed,
    underwater,
    underwater_dark,
    memory,
    z_overlay
};

constexpr size_t TILESET_NO_WARP = 0;  // 0 hash means no warp

// Result from texture lookup, includes warp-induced offset for rendering
struct texture_result {
    const texture *tex = nullptr;
    point warp_offset;  // Additional offset caused by UV warp extending beyond sprite bounds
};

constexpr int TILESET_NO_MASK = -1;
constexpr SDL_Color TILESET_NO_COLOR = {0, 0, 0, 0};

struct tint_config {
    SDL_Color color = TILESET_NO_COLOR;
    tint_blend_mode blend_mode = tint_blend_mode::tint;
    float contrast = 1.0f;    // 1.0 = no change, absent = skip
    float saturation = 1.0f;  // 1.0 = no change, absent = skip
    float brightness = 1.0f;  // 1.0 = no change, absent = skip

    bool has_value() const {
        return color != TILESET_NO_COLOR
               || fabs( contrast - 1.0f ) > 0.001f
               || fabs( saturation - 1.0f ) > 0.001f
               || fabs( brightness - 1.0f ) > 0.001f;
    }

    bool operator==( const tint_config &other ) const {
        return color == other.color
               && blend_mode == other.blend_mode
               && contrast == other.contrast
               && saturation == other.saturation
               && brightness == other.brightness;
    }

    // Implicit conversions for backward compatibility and convenience
    tint_config() = default;
    tint_config( const std::optional<SDL_Color> &c ) : color( c.value_or( TILESET_NO_COLOR ) ) {}
    tint_config( const std::nullopt_t & ) : color( TILESET_NO_COLOR ) {}
    tint_config( const SDL_Color &c ) : color( c ) {}
    tint_config( const RGBColor &c ) : color( static_cast<SDL_Color>( c ) ) {}
    tint_config( const nc_color &c ) : color( static_cast<SDL_Color>( curses_color_to_RGB( c ) ) ) {}
};

using color_tint_pair = std::pair<tint_config, tint_config>;  // {bg, fg}

struct render_light_tint {
    SDL_Color color = TILESET_NO_COLOR;
    uint8_t alpha = 0;

    bool has_value() const {
        return alpha != 0 && color != TILESET_NO_COLOR;
    }
};

struct tileset_lookup_key {
    int sprite_index;
    int mask_index;
    tileset_fx_type effect;
    tint_config tint;
    size_t warp_hash;  // Hash of warp surface content, or TILESET_NO_WARP (0)
    point sprite_offset;  // Tile offset for UV warp coordinate mapping

    bool operator==( const tileset_lookup_key &other ) const {
        return sprite_index == other.sprite_index
               && mask_index == other.mask_index
               && effect == other.effect
               && tint == other.tint
               && warp_hash == other.warp_hash
               && sprite_offset == other.sprite_offset;
    }
};

template <>
struct std::hash<tileset_lookup_key> {
    size_t operator()( const tileset_lookup_key &v ) const noexcept {
        std::size_t seed = 0;
        cata::hash_combine( seed, v.sprite_index );
        cata::hash_combine( seed, v.mask_index );
        cata::hash_combine( seed, v.effect );
        {
            const union {
                SDL_Color sdl;
                uint32_t val;
            } color = { v.tint.color };
            cata::hash_combine( seed, color.val );
        }
        cata::hash_combine( seed, static_cast<uint8_t>( v.tint.blend_mode ) );
        cata::hash_combine( seed, v.tint.contrast );
        cata::hash_combine( seed, v.tint.saturation );
        cata::hash_combine( seed, v.tint.brightness );
        cata::hash_combine( seed, v.warp_hash );
        cata::hash_combine( seed, v.sprite_offset.x );
        cata::hash_combine( seed, v.sprite_offset.y );
        return seed;
    }
};

class tileset
{
    private:
        struct season_tile_value {
            tile_type *default_tile = nullptr;
            std::optional<tile_lookup_res> season_tile = std::nullopt;
        };

        std::string tileset_id;
        /// "overlay_ordering" of the tileset configs. cata_tiles::load_tileset copies it to
        /// tileset_mutation_overlay_ordering for the main tile context.
        std::map<std::string, int> mutation_overlay_ordering;

        int tile_width;
        int tile_height;
        int zlevel_height = 0;
        bool iso = false;
        float prevent_occlusion_min_dist = 0.0f;
        float prevent_occlusion_max_dist = 0.0f;

        // multiplier for pixel-doubling tilesets
        float tile_pixelscale;

#if defined(DYNAMIC_ATLAS)
        std::unique_ptr<dynamic_atlas> tileset_atlas;
        // Stores texture + warp offset for each unique combination of sprite/effects/warp
        struct tile_lookup_entry {
            texture tex;
            point warp_offset;  // Offset induced by UV warp extending beyond sprite bounds
        };
        mutable std::unordered_map<tileset_lookup_key, tile_lookup_entry> tile_lookup;
    public:
        dynamic_atlas *texture_atlas() const { return tileset_atlas.get(); }
    private:
#else
        std::vector<texture> tile_values;
        std::vector<texture> shadow_tile_values;
        std::vector<texture> night_tile_values;
        std::vector<texture> overexposed_tile_values;
        std::vector<texture> underwater_tile_values;
        std::vector<texture> underwater_dark_tile_values;
        std::vector<texture> memory_tile_values;
        std::vector<texture> z_overlay_values;
#endif

        std::unordered_map<std::string, tile_type> tile_ids;
        std::unordered_map<std::string, color_tint_pair> tints;
        std::unordered_map<std::string, std::pair<std::string, bool>> tint_pairs;
        // caches both "default" and "_season_XXX" tile variants (to reduce the number of lookups)
        // either variant can be either a `nullptr` or a pointer/reference to the real value (stored inside `tile_ids`)
        std::unordered_map<std::string, season_tile_value>
        tile_ids_by_season[season_type::NUM_SEASONS];

        // State-based UV modifiers (index 0 = highest priority)
        std::vector<state_modifier_group> state_modifiers;
        // Global overlay filters for UV warping (used when group has no filters)
        std::vector<std::string> global_warp_whitelist;
        std::vector<std::string> global_warp_blacklist;

#if defined(DYNAMIC_ATLAS)
        // Cached warp (UV modifier) surfaces, keyed by content hash
        // Each entry contains: surface, offset (for oversized modifiers), and offset_mode flag
        struct warp_cache_entry {
            SDL_Surface_Ptr surface;
            point offset;
            bool offset_mode;
        };
        mutable std::unordered_map<size_t, warp_cache_entry> warp_cache;
#endif

        friend class tileset_loader;

    public:
        int get_tile_width() const {
            return tile_width;
        }
        int get_tile_height() const {
            return tile_height;
        }
        float get_tile_pixelscale() const {
            return tile_pixelscale;
        }
        auto get_tile_ids() const -> const std::unordered_map<std::string, tile_type> & { // *NOPAD*
            return tile_ids;
        }
        auto get_zlevel_height() const -> int {
            return zlevel_height;
        }
        auto is_iso() const -> bool { return iso; }
        auto get_mutation_overlay_ordering() const -> const std::map<std::string, int> & { // *NOPAD*
            return mutation_overlay_ordering;
        }
        auto get_prevent_occlusion_min_dist() const -> float {
            return prevent_occlusion_min_dist;
        }
        auto get_prevent_occlusion_max_dist() const -> float {
            return prevent_occlusion_max_dist;
        }
        const std::string &get_tileset_id() const {
            return tileset_id;
        }

        texture_result get_or_default( const int sprite_index, const int mask_index,
                                       const tileset_fx_type &type,
                                       const tint_config &tint = {},
                                       const size_t warp_hash = TILESET_NO_WARP,
                                       const point sprite_offset = point_zero ) const;


        tile_type &create_tile_type( const std::string &id, tile_type &&new_tile_type );
        const tile_type *find_tile_type( const std::string &id ) const;
        /**
         * Looks up tile by id + season suffix AND just raw id
         * Example: if id == "t_tree_apple" and season == SPRING
         *    will first look up "t_tree_apple_season_spring"
         *    if not found, will look up "t_tree_apple"
         *    if still nothing is found, will return std::nullopt
         * @param id : "raw" tile id (without season suffix)
         * @param season : season suffix encoded as season_type enum
         * @return std::nullopt if no tile is found,
         *    std::optional with found id (e.g. "t_tree_apple_season_spring" or "t_tree_apple) and found tile.
         *
         * Note: this method is guaranteed to return pointers to the keys and values stored inside the
         * `tileset::tile_ids` collection. I.e. result of this method call is invalidated when
         *  the corresponding `tileset` is invalidated.
         */
        std::optional<tile_lookup_res> find_tile_type_by_season( const std::string &id,
                season_type season ) const;

        const std::vector<state_modifier_group> &get_state_modifiers() const {
            return state_modifiers;
        }
        const std::vector<std::string> &get_global_warp_whitelist() const {
            return global_warp_whitelist;
        }
        const std::vector<std::string> &get_global_warp_blacklist() const {
            return global_warp_blacklist;
        }

#if defined(DYNAMIC_ATLAS)
        /// Finds the pixels of sprite @p sprite_index for UV remapping, without a GPU readback.
        /// Returns true, the CPU copy of its atlas sheet and the sprite's rectangle in it, or
        /// false, nullptr and an empty rectangle when the tileset has no such sprite.
        std::tuple<bool, SDL_Surface *, SDL_Rect> get_sprite_surface( int sprite_index ) const;

        /**
         * Register a warp (UV modifier) surface and return its content hash.
         * The surface is moved into the cache and owned by the tileset.
         * @param surface The UV modifier surface to register
         * @param offset The offset for oversized modifier sprites
         * @param offset_mode True for offset mode, false for normalized mode
         * @return The warp_hash to use with get_or_default()
         */
        size_t register_warp_surface( SDL_Surface_Ptr surface, const point offset,
                                      const bool offset_mode ) const;

        /** Get a registered warp surface by hash. Returns nullptr if not found. */
        std::tuple<SDL_Surface *, point, bool> get_warp_surface( const size_t warp_hash ) const;

        /** Clear all cached warp surfaces (call at start of new character render). */
        void clear_warp_cache() const;
#endif

        std::pair<std::string, bool> get_tint_controller( const std::string &tint_type );

        const color_tint_pair *get_tint( const std::string &tint_id );
        bool try_get_tint( const std::string &tint_id, color_tint_pair &tint );
};

class tileset_loader
{
    private:
        tileset &ts;
        const SDL_Renderer_Ptr &renderer;

        /// Image of the base config, also used by mod configs with a single "tiles" array.
        std::string base_img_path;
        /// Color names of "default_tint" in read order, looked up in finish_load: the named colors
        /// are game data, which the main thread may still be reading during load_base.
        std::vector<std::string> tint_names;
        /// Tile id -> index in tint_names.
        std::unordered_map<std::string, size_t> tint_of_tile;
#if defined(DYNAMIC_ATLAS)
        struct placed_sprite {
            int index;
            atlas_sprite sprite;
        };
        /// Sprites placed in the atlas, added to the tile lookup in finish_load once their
        /// sheets have textures.
        std::vector<placed_sprite> placed_sprites;
#endif

        point sprite_offset;
        point sprite_offset_retracted;
        float sprite_pixelscale = 1.0f;

        int sprite_width = 0;
        int sprite_height = 0;

        int offset = 0;
        int sprite_id_offset = 0;
        int size = 0;

        int R = 0;
        int G = 0;
        int B = 0;

        int tile_atlas_width = 0;

        void ensure_default_item_highlight();

        /** Returns false if failed to create texture. */
        bool copy_surface_to_texture( const SDL_Surface_Ptr &surf, point offset,
                                      std::vector<texture> &target ) const;

        bool copy_surface_to_dynamic_atlas( const SDL_Surface_Ptr &surf, point offset ) ;

        /** Returns false if failed to create texture(s). */
        bool create_textures_from_tile_atlas( const SDL_Surface_Ptr &tile_atlas, point offset );

        void process_variations_after_loading( weighted_int_list<std::vector<int>> &v );

        void add_ascii_subtile( tile_type &curr_tile, const std::string &t_id, int sprite_id,
                                const std::string &s_id );
        void load_ascii_set( const JsonObject &entry );

        tile_type &load_tile( const JsonObject &entry, const std::string &id );

        void load_tile_spritelists( const JsonObject &entry, weighted_int_list<std::vector<int>> &vs,
                                    const std::string &objname );

        void load_ascii( const JsonObject &config );
        /** Load tileset, R,G,B, are the color components of the transparent color
         * Returns the number of tiles that have been loaded from this tileset image
         * @param pump_events Handle window events and refresh the screen when necessary.
         *        Please ensure that the tileset is not accessed when this method is
         *        executing if you set it to true.
         * @throw std::exception If the image can not be loaded.
         */
        void load_tileset( const std::string &path, bool pump_events );
        /**
         * Load tiles from json data.This expects a "tiles" array in
         * <B>config</B>. That array should contain all the tile definition that
         * should be taken from an tileset image.
         * Because the function only loads tile definitions for a single tileset
         * image, only tile indices (tile_type::fg tile_type::bg) in the interval
         * [0,size].
         * The <B>offset</B> is automatically added to the tile index.
         * sprite offset dictates where each sprite should render in its tile
         * @throw std::exception On any error.
         */
        void load_tilejson_from_file( const JsonObject &config );

        /** Load state-based UV modifiers from the "state-modifiers" JSON array. */
        void load_state_modifiers( const JsonObject &config );

        /**
         * Helper function called by load.
         * @param pump_events Handle window events and refresh the screen when necessary.
         *        Please ensure that the tileset is not accessed when this method is
         *        executing if you set it to true.
         * @throw std::exception On any error.
         */
        void load_internal( const JsonObject &config, const std::string &tileset_root,
                            const std::string &img_path, bool pump_events );
    public:
        tileset_loader( tileset &ts, const SDL_Renderer_Ptr &r ) : ts( ts ), renderer( r ) {
        }
        /**
         * load_base, then finish_load unless @p precheck.
         * @throw std::exception On any error.
         * @param tileset_id Ident of the tileset, as it appears in the options.
         * @param precheck If tue, only loads the meta data of the tileset (tile dimensions).
         * @param pump_events Handle window events and refresh the screen when necessary.
         *        Please ensure that the tileset is not accessed when this method is
         *        executing if you set it to true.
         */
        void load( const std::string &tileset_id, bool precheck, bool pump_events = false );
        /// Arguments of @ref load_base, see @ref load.
        struct base_options {
            std::string tileset_id;
            bool precheck = false;
            bool pump_events = false;
        };
        /// Loads the tile info and the base config with its sprites. With DYNAMIC_ATLAS and
        /// without `pump_events`, it reads no game data and calls only renderer functions that
        /// SDL allows on any thread: safe on a pool worker while the main thread reads the game data.
        /// @throw std::exception On any error.
        auto load_base( const base_options &opts ) -> void;
        /// Loads the mod tilesets, which need the game data, then creates the textures.
        /// Main thread only, after load_base.
        /// @throw std::exception On any error.
        auto finish_load( bool pump_events ) -> void;
};

enum class text_alignment : int {
    left,
    center,
    right,
};

struct formatted_text {
    std::string text;
    int color;
    text_alignment alignment;

    formatted_text( const std::string &text, const int color, const text_alignment alignment )
        : text( text ), color( color ), alignment( alignment ) {
    }

    formatted_text( const std::string &text, int color, direction text_direction );
};

class idle_animation_manager
{
    private:
        int frame = 0;
        bool enabled_ = false;
        bool present_ = false;

    public:
        /** Set whether idle animations are enabled. */
        void set_enabled( bool enabled ) {
            enabled_ = enabled;
        }

        /** Prepare for redraw (clear cache, advance frame) */
        void prepare_for_redraw();

        /** Whether idle animations are enabled */
        bool enabled() const {
            return enabled_;
        }

        /** Current animation frame (increments by approx. 60 per second) */
        int current_frame() const {
            return frame;
        }

        /** Mark presence of an idle animation on screen */
        void mark_present() {
            present_ = true;
        }

        /** Whether there are idle animations on screen */
        bool present() const {
            return present_;
        }
};

/** type used for color blocks overlays.
 * first: The SDL blend mode used for the color.
 * second:
 *     - A point where to draw the color block (x, y)
 *     - The color of the block at 'point'.
 */
using color_block_overlay_container = std::pair<SDL_BlendMode, std::multimap<point, SDL_Color>>;

struct tile_render_info;
class Creature;

struct tile_search_result {
    const tile_type *tt;
    std::string found_id;
};

struct tile_search_params {
    // String id of the tile to draw.
    const std::string &id;
    // Category of the tile to draw.
    TILE_CATEGORY category;
    // if id is not found, try to find a tile for the category+subcategory combination
    const std::string &subcategory;
    // variant of the tile
    int subtile;
    // rotation: { UP = 0, LEFT = 1, DOWN = 2, RIGHT = 3 }
    int rota;
};

class cata_tiles
{
    public:
        cata_tiles( const SDL_Renderer_Ptr &render,
                    const GeometryRenderer_Ptr &geometry );
        ~cata_tiles();

        /** Reload tileset, with the given scale. Scale is divided by 16 to allow for
         * scales < 1 without risking float inaccuracies. */
        void set_draw_scale( float scale );

        /** Tries to find tile with specified parameters and return it if exists **/
        std::optional<tile_search_result> tile_type_search( const tile_search_params &tile );

        void on_options_changed();

        /** Draw to screen */
        void draw( point dest, const tripoint_bub_ms &center, int width, int height,
                   std::multimap<point, formatted_text> &overlay_strings,
                   color_block_overlay_container &color_blocks );
        void draw_om( point dest, const tripoint_abs_omt &center_abs_omt, bool blink );

        bool terrain_requires_animation() const;

        /** Simply displays character on a screen with given X,Y position **/
        void display_character( const Character &ch, const point_bub_ms &p );

        /** Minimap functionality */
        void draw_minimap( point dest, const tripoint_bub_ms &center, int width, int height );
        bool minimap_requires_animation() const;
        void reset_minimap();

    protected:
        /** How many rows and columns of tiles fit into given dimensions **/
        void get_window_tile_counts( int width, int height, int &columns, int &rows ) const;

        std::optional<tile_lookup_res> find_tile_with_season( const std::string &id ) const;

        // this templated method is used only from it's own cpp file, so it's ok to declare it here
        template<typename T>
        std::optional<tile_lookup_res>
        find_tile_looks_like_by_string_id( const std::string &id, TILE_CATEGORY category,
                                           int looks_like_jumps_limit ) const;


        bool find_overlay_looks_like( bool male, const std::string &overlay, std::string &draw_id );

        /**
         * @brief Try to draw a tile using the given id. calls draw_tile_at() at the end.
         *
         * @param id String id of the tile to draw.
         * @param category Category of the tile to draw.
         * @param subcategory if id is not found, try to find a tile for the category+subcategory combination
         * @param subtile variant of the tile
         * @param rota rotation: { UP = 0, LEFT = 1, DOWN = 2, RIGHT = 3 }
         * @param pos Tripoint of the tile to draw.
         * @param bg_color
         * @param fg_color
         * @param ll light level
         * @param apply_visual_effects use night vision and underwater colors?
         * @param overlay_count how blue the tile looks for lower z levels
         * @param as_independent_entity draw tile as single entity to the screen
         *                              (like if you would to display something unrelated to game map context
         *                              e.g. character preview tile in character creation screen)
         * @return always true
         */
        bool draw_from_id_string( const tile_search_params &tile, const tripoint_bub_ms &pos,
                                  const tint_config &bg_tint,
                                  const tint_config &fg_tint,
                                  lit_level ll, bool apply_visual_effects,
                                  int overlay_count,
                                  bool as_independent_entity ) {
            int discard = 0;
            return draw_from_id_string(
                       tile, pos, bg_tint, fg_tint,
                       ll, apply_visual_effects, overlay_count,
                       as_independent_entity, discard
                   );
        }

        /**
         * @brief Try to draw a tile using the given id. calls draw_tile_at() at the end.
         *
         * @param tile Tile to draw from
         * @param pos Tripoint of the tile to draw.
         * @param bg_tint
         * @param fg_tint
         * @param ll light level
         * @param apply_visual_effects use night vision and underwater colors?
         * @param overlay_count how blue the tile looks for lower z levels
         * @param as_independent_entity draw tile as single entity to the screen
         *                              (like if you would to display something unrelated to game map context
         *                              e.g. character preview tile in character creation screen)
         * @param height_3d return parameter for height of the sprite
         * @return always true
         */
        bool draw_from_id_string( const tile_search_params &tile, const tripoint_bub_ms &pos,
                                  const tint_config &bg_tint,
                                  const tint_config &fg_tint,
                                  lit_level ll, bool apply_visual_effects,
                                  int overlay_count, bool as_independent_entity,
                                  int &height_3d );
        /**
        * @brief Draw overmap tile, if it's transparent, then draw lower tile first
        *
        * @param id String id of the tile to draw.
        * @param rotation { UP = 0, LEFT = 1, DOWN = 2, RIGHT = 3 }
        * @param subtile variant of the tile
        * @param base_z_offset Z offset from given position, used to calculate overlay opacity
        */
        void draw_om_tile_recursively( const tripoint_abs_omt omp, const std::string &id, int rotation,
                                       int subtile, int base_z_offset );

        /**
         * @brief Try to draw either foreground or background using the given reference.
         *
         * @param tile Tile to draw.
         * @param p Point to draw the tile at.
         * @param loc_rand picked random int
         * @param is_fg is foreground layer
         * @param rota rotation: { UP = 0, LEFT = 1, DOWN = 2, RIGHT = 3 }
         * @param tint tint configuration (color, contrast, saturation)
         * @param ll light level
         * @param apply_visual_effects use night vision and underwater colors?
         * @param overlay_count how blue the tile looks for lower z levels
         * @param height_3d return parameter for height of the sprite (use nullptr to discard)
         * @param warp_hash UV warp surface hash, or TILESET_NO_WARP
         * @return always true.
         */
        bool draw_sprite_at( const tile_type &tile, point_bub_ms p,
                             unsigned int loc_rand, bool is_fg, int rota,
                             const tint_config &tint, lit_level ll,
                             bool apply_visual_effects, int overlay_count,
                             int *height_3d, int retract = 0,
                             size_t warp_hash = TILESET_NO_WARP,
                             const render_light_tint &light_tint = {} );

        /**
         * @brief Calls draw_sprite_at() twice each for foreground and background.
         *
         * @param tile Tile to draw.
         * @param p Point to draw the tile at.
         * @param loc_rand picked random int
         * @param rota rotation: { UP = 0, LEFT = 1, DOWN = 2, RIGHT = 3 }
         * @param bg_tint background tint configuration
         * @param fg_tint foreground tint configuration
         * @param ll light level
         * @param apply_visual_effects use night vision and underwater colors?
         * @param height_3d return parameter for height of the sprite
         * @param overlay_count how blue the tile looks for lower z levels
         * @return always true.
         */
        bool draw_tile_at( const tile_type &tile, point_bub_ms p,
                           unsigned int loc_rand, int rota,
                           const tint_config &bg_tint, const tint_config &fg_tint,
                           lit_level ll, bool apply_visual_effects, int &height_3d,
                           int overlay_count, int retract,
                           const render_light_tint &light_tint = {} );

        /**
         * @brief Draws a colored solid color tile at position, with optional blending
         *
         * @param color Color to draw.
         * @param p Point to draw the tile at.
         * @param blend_mode Blend mode to draw the tile with
         * @return always true.
         */
        bool draw_color_at(
            const SDL_Color &color, point_bub_ms p, SDL_BlendMode blend_mode = SDL_BLENDMODE_NONE );

    public:
        /** Tile Picking */
        void get_tile_values( int t, const int *tn, int &subtile, int &rotation );

        // as get_tile_values, but for unconnected tiles, infer rotation from surrouding walls
        void get_tile_values_with_ter( const tripoint_bub_ms &p, int t, const int *tn, int &subtile,
                                       int &rotation );

        void get_connect_values( const tripoint_bub_ms &p, int &subtile, int &rotation, int connect_group,
                                 const std::map<tripoint_bub_ms, ter_id> &ter_override );

        void get_furn_connect_values( const tripoint_bub_ms &p, int &subtile, int &rotation,
                                      int connect_group,
                                      const std::map<tripoint_bub_ms, furn_id> &furn_override );

        void get_terrain_orientation( const tripoint_bub_ms &p, int &rota, int &subtile,
                                      const std::map<tripoint_bub_ms, ter_id> &ter_override,
                                      const bool ( &invisible )[5] );

        void get_rotation_and_subtile( char val, int &rota, int &subtile );

    protected:
        /** Map memory */
        static bool has_memory_at( const tripoint_bub_ms &p );
        static auto get_ter_memory_at( const tripoint_bub_ms &p ) -> std::optional<memorized_terrain_tile>;
        static auto get_furn_memory_at( const tripoint_bub_ms &p ) -> std::optional<memorized_terrain_tile>;
        static auto get_trap_memory_at( const tripoint_bub_ms &p ) -> std::optional<memorized_terrain_tile>;
        static auto get_field_memory_at( const tripoint_bub_ms &p ) ->
        std::optional<memorized_terrain_tile>;
        static auto get_vpart_memory_at( const tripoint_bub_ms &p ) ->
        std::optional<memorized_terrain_tile>;

        /** Drawing Layers */
        bool would_apply_vision_effects( visibility_type visibility ) const;
        bool apply_vision_effects( const tripoint_bub_ms &pos, visibility_type visibility );

        bool draw_block( const tripoint_bub_ms &p, SDL_Color color, int scale );

        auto get_overmap_color( overmapbuffer &o, const tripoint_abs_omt &p ) const
        -> color_tint_pair;
        auto get_terrain_color( const ter_t &t, const map &m, const tripoint_bub_ms &p ) const
        -> color_tint_pair;
        auto get_furniture_color( const furn_t &f, const map &m, const tripoint_bub_ms &p ) const
        -> color_tint_pair;
        auto get_graffiti_color( const map &m, const tripoint_bub_ms &p ) const -> color_tint_pair;
        auto get_trap_color( const trap &tr, const map &map, tripoint_bub_ms tripoint ) const
        -> color_tint_pair;
        auto get_field_color( const field &f, const map &m, const tripoint_bub_ms &p ) const
        -> color_tint_pair;
        auto get_item_color( const item &i, const map &m, const tripoint_bub_ms &p ) const
        -> color_tint_pair;
        auto get_vpart_color(
            const optional_vpart_position &vp, const map &m, const tripoint_bub_ms &p,
            bool use_roof = false ) const -> color_tint_pair;
        auto get_monster_color( const monster &mon, const map &m, const tripoint_bub_ms &p ) const
        -> color_tint_pair;
        auto get_character_color( const Character &ch, const map &m, const tripoint_bub_ms &p ) const
        -> color_tint_pair;
        auto get_effect_color(
            const effect &eff, const Character &c, const map &m, const tripoint_bub_ms &p ) const
        -> color_tint_pair;
        auto get_bionic_color(
            const bionic &bio, const Character &c, const map &m, const tripoint_bub_ms &p ) const
        -> color_tint_pair;
        auto get_mutation_color(
            const mutation &mut, const Character &c, const map &m, const tripoint_bub_ms &p ) const
        -> color_tint_pair;

        bool draw_terrain( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                           const bool ( &invisible )[5], int z_drop );
        bool draw_furniture( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                             const bool ( &invisible )[5], int z_drop );
        bool draw_graffiti( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                            const bool ( &invisible )[5], int z_drop );
        bool draw_trap( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                        const bool ( &invisible )[5], int z_drop );
        bool draw_field_or_item( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                                 const bool ( &invisible )[5], int z_drop );
        bool draw_vpart( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                         const bool ( &invisible )[5], int z_drop );
        bool draw_critter_at( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                              const bool ( &invisible )[5], int z_drop );
        bool draw_zone_mark( const tripoint_bub_ms &p, lit_level ll, int &height_3d,
                             const bool ( &invisible )[5], int z_drop );
        bool draw_zombie_revival_indicators( const tripoint_bub_ms &pos, lit_level ll, int &height_3d,
                                             const bool ( &invisible )[5], int z_drop );
        void draw_entity_with_overlays( const Character &ch, const tripoint_bub_ms &p, lit_level ll,
                                        int &height_3d, bool as_independent_entity = false );

        /** Builds composite UV modifier for character's current states. Returns (surface, offset).
         *  @param group_filter Optional filter: if non-empty, only include groups where filter[i] is true.
         */
        std::tuple<SDL_Surface_Ptr, point> build_composite_uv_modifier( const Character &ch,
                const int width, const int height, const std::vector<bool> &group_filter );
        std::tuple<SDL_Surface_Ptr, point> build_composite_uv_modifier( const Character &ch,
                const int width, const int height );

        bool draw_item_highlight( const tripoint_bub_ms &pos );

    public:
        /// The tile to draw instead of the creature's own sprite, if one is set and the tileset
        /// has a sprite for it.
        auto sprite_override_tile( const Creature &critter ) const -> std::optional<std::string>;
        auto find_tile_looks_like( const std::string &id, TILE_CATEGORY category,
                                   int looks_like_jumps_limit = 10 ) const -> std::optional<tile_lookup_res>;

        // Animation layers
        void init_explosion( const tripoint_bub_ms &p, int radius, const std::string &name );
        void draw_explosion_frame();
        void void_explosion();

        void init_custom_explosion_layer( const std::map<tripoint_bub_ms, explosion_tile> &layer,
                                          const std::string &name );
        void draw_custom_explosion_frame();
        void void_custom_explosion();

        void init_draw_cone_aoe( const tripoint_bub_ms &origin, const one_bucket &layer );
        void draw_cone_aoe_frame();
        void void_cone_aoe();

        void init_draw_bullet( const tripoint_bub_ms &p, std::string name, int rotation );
        void init_draw_bullets( const std::vector<tripoint_bub_ms> &ps,
                                const std::vector<std::string> &names,
                                const std::vector<int> &rotations );
        void draw_bullet_frame();
        void void_bullet();

        void init_draw_hit( const tripoint_bub_ms &p, std::string name );
        void draw_hit_frame();
        void void_hit();

        void draw_footsteps_frame( const tripoint_bub_ms &center );

        // pseudo-animated layer, not really though.
        void init_draw_line( const tripoint_bub_ms &p, std::vector<tripoint_bub_ms> trajectory,
                             std::string line_end_name, bool target_line );
        void draw_line();
        void void_line();

        void init_draw_cursor( const tripoint_bub_ms &p );
        void draw_cursor();
        void void_cursor();

        void init_draw_highlight( const tripoint_bub_ms &p );
        void draw_highlight();
        void void_highlight();

        void init_draw_weather( weather_printable weather, std::string name );
        void draw_weather_frame();
        void void_weather();

        void init_draw_sct();
        void draw_sct_frame( std::multimap<point, formatted_text> &overlay_strings );
        void void_sct();

        void init_draw_zones( const zone_draw_options &options );
        void draw_zones_frame( std::multimap<point, formatted_text> &overlay_strings );
        void void_zones();

        void init_draw_radiation_override( const tripoint_bub_ms &p, int rad );
        void void_radiation_override();

        void init_draw_terrain_override( const tripoint_bub_ms &p, const ter_id &id );
        void void_terrain_override();

        void init_draw_furniture_override( const tripoint_bub_ms &p, const furn_id &id );
        void void_furniture_override();

        void init_draw_graffiti_override( const tripoint_bub_ms &p, bool has );
        void void_graffiti_override();

        void init_draw_trap_override( const tripoint_bub_ms &p, const trap_id &id );
        void void_trap_override();

        void init_draw_field_override( const tripoint_bub_ms &p, const field_type_id &id );
        void void_field_override();

        void init_draw_item_override( const tripoint_bub_ms &p, const itype_id &id, const mtype_id &mid,
                                      bool hilite );
        void void_item_override();

        void init_draw_vpart_override( const tripoint_bub_ms &p, const vpart_id &id, int part_mod,
                                       units::angle veh_dir, bool hilite, point mount );
        void void_vpart_override();

        void init_draw_below_override( const tripoint_bub_ms &p, bool draw );
        void void_draw_below_override();

        void init_draw_monster_override( const tripoint_bub_ms &p, const mtype_id &id, int count,
                                         bool more, Attitude att );
        void void_monster_override();

        bool has_draw_override( const tripoint_bub_ms &p ) const;
    public:
        /**
         * Initialize the current tileset (load tile images, load mapping), using the current
         * tileset as it is set in the options.
         * @param tileset_id Ident of the tileset, as it appears in the options.
         * @param mod_list List of active world mods, for correct caching behavior.
         * @param precheck If true, only loads the meta data of the tileset (tile dimensions).
         * @param force If true, forces loading the tileset even if it is already loaded.
         * @param pump_events Handle window events and refresh the screen when necessary.
         *        Please ensure that the tileset is not accessed when this method is
         *        executing if you set it to true.
         * @throw std::exception On any error.
         */
        void load_tileset(
            const std::string &tileset_id,
            const std::vector<mod_id> &mod_list,
            bool precheck = false,
            bool force = false,
            bool pump_events = false
        );
        /// False when the loaded tileset is kept by @ref load_tileset without force.
        auto needs_tileset_load( const std::string &tileset_id,
                                 const std::vector<mod_id> &mod_list ) const -> bool;
        /**
         * Reinitializes the current tileset, like @ref init, but using the original screen information.
         * @throw std::exception On any error.
         */
        void reinit();

        int get_tile_height() const {
            return tile_height;
        }
        int get_tile_width() const {
            return tile_width;
        }
        float get_tile_ratiox() const {
            return tile_ratiox;
        }
        float get_tile_ratioy() const {
            return tile_ratioy;
        }
        /// Whether this context's tileset is isometric. Shadows the global ::tile_iso, which follows tilecontext.
        bool tile_iso = false;
        void do_tile_loading_report( const std::function<void( std::string )> &out );
        point player_to_screen( point_bub_ms ) const;
        static std::vector<options_manager::id_and_option> build_renderer_list();
        static std::vector<options_manager::id_and_option> build_display_list();
    private:
        std::string get_omt_id_rotation_and_subtile(
            const tripoint_abs_omt &omp, int &rota, int &subtile );
    protected:
        template <typename maptype>
        void tile_loading_report( const maptype &tiletypemap, TILE_CATEGORY category,
                                  std::function<void( std::string )> out, const std::string &prefix = "" );
        template <typename arraytype>
        void tile_loading_report( const arraytype &array, int array_length, TILE_CATEGORY category,
                                  std::function<void( std::string )> out, const std::string &prefix = "" );
        template <typename basetype>
        void tile_loading_report( size_t count, TILE_CATEGORY category,
                                  std::function<void( std::string )> out,
                                  const std::string &prefix );
        /**
         * Generic tile_loading_report, begin and end are iterators, id_func translates the iterator
         * to an id string (result of id_func must be convertible to string).
         */
        template<typename Iter, typename Func>
        void lr_generic( Iter begin, Iter end, Func id_func, TILE_CATEGORY category,
                         std::function<void( std::string )> out, const std::string &prefix );
        /** Lighting */
        void init_light();

        /** Variables */
        const SDL_Renderer_Ptr &renderer;
        const GeometryRenderer_Ptr &geometry;
        /** Currently loaded tileset. */
        std::unique_ptr<tileset> tileset_ptr;
        /** List of mods with which @ref tileset_ptr was loaded. */
        std::vector<mod_id> tileset_mod_list_stamp;

        int tile_height = 0;
        int tile_width = 0;
        // The width and height of the area we can draw in,
        // measured in map coordinates, *not* in pixels.
        int screentile_width = 0;
        int screentile_height = 0;
        float tile_ratiox = 0.0f;
        float tile_ratioy = 0.0f;

        idle_animation_manager idle_animations;

        bool in_animation = false;

        bool do_draw_explosion = false;
        bool do_draw_custom_explosion = false;
        bool do_draw_bullet = false;
        bool do_draw_hit = false;
        bool do_draw_line = false;
        bool do_draw_cursor = false;
        bool do_draw_highlight = false;
        bool do_draw_weather = false;
        bool do_draw_sct = false;
        bool do_draw_zones = false;
        bool do_draw_cone_aoe = false;

        tripoint_bub_ms exp_pos;
        int exp_rad = 0;
        std::string exp_name;

        std::map<tripoint_bub_ms, explosion_tile> custom_explosion_layer;

        tripoint_bub_ms cone_aoe_origin;
        one_bucket cone_aoe_layer;

        std::vector<tripoint_bub_ms> bul_pos;
        std::vector<std::string> bul_id;
        std::vector<int> bul_rotation;

        tripoint_bub_ms hit_pos;
        std::string hit_entity_id;

        tripoint_bub_ms line_pos;
        bool is_target_line = false;
        std::vector<tripoint_bub_ms> line_trajectory;
        std::string line_endpoint_id;

        std::vector<tripoint_bub_ms> cursors;
        std::vector<tripoint_bub_ms> highlights;

        weather_printable anim_weather;
        std::string weather_name;

        tripoint_bub_ms zone_start;
        tripoint_bub_ms zone_end;
        tripoint_rel_ms zone_offset;
        std::vector<tripoint_bub_ms> zone_points;
        std::unordered_set<tripoint_bub_ms> zone_point_lookup;

        // offset values, in tile coordinates, not pixels
        point_bub_ms o;
        // offset for drawing, in pixels.
        point op;

        std::map<tripoint_bub_ms, int> radiation_override;
        std::map<tripoint_bub_ms, ter_id> terrain_override;
        std::map<tripoint_bub_ms, furn_id> furniture_override;
        std::map<tripoint_bub_ms, bool> graffiti_override;
        std::map<tripoint_bub_ms, trap_id> trap_override;
        std::map<tripoint_bub_ms, field_type_id> field_override;
        // bool represents item highlight
        std::map<tripoint_bub_ms, std::tuple<itype_id, mtype_id, bool>> item_override;
        // int, angle, bool represents part_mod, veh_dir, and highlight respectively
        // point represents the mount direction
        std::map<tripoint_bub_ms, std::tuple<vpart_id, int, units::angle, bool, point>> vpart_override;
        std::map<tripoint_bub_ms, bool> draw_below_override;
        // int represents spawn count
        std::map<tripoint_bub_ms, std::tuple<mtype_id, int, bool, Attitude>> monster_override;
        pimpl<std::vector<tile_render_info>> draw_points_cache;

    private:
        /**
         * Tracks active night vision goggle status for each draw call.
         * Allows usage of night vision tilesets during sprite rendering.
         */
        bool nv_goggles_activated = false;
        bool env_goggles_activated = false;

        // Active warp hash for character rendering (0 if none)
        size_t active_warp_hash = TILESET_NO_WARP;

        pimpl<pixel_minimap> minimap;

    public:
        std::string memory_map_mode = "color_pixel_sepia";
        tileset *current_tileset() const { return tileset_ptr.get(); }
};
