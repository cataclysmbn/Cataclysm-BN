#include "tile_helpers.h"

#if defined(TILES)

#    include "game/game.h"
#    include "sdl/cata_tiles.h"
#    include "sdl/sdl_geometry.h"
#    include "sdl/sdl_utils.h"
#    include "sdl/sdl_wrappers.h"
#    include "sdl/sdltiles.h"
#    include "utils/cached_options.h"
#    include "utils/type_id.h"

#    include <SDL3/SDL.h>
#    include <algorithm>
#    include <cstddef>
#    include <cstring>
#    include <exception>
#    include <ranges>
#    include <utility>
#    include <vector>

auto to_rgba(SDL_Surface* const surf) -> SDL_Surface_Ptr {
    return SDL_Surface_Ptr(SDL_ConvertSurface(surf, SDL_PIXELFORMAT_RGBA32));
}

auto texture_pixels(SDL_Renderer* const renderer, SDL_Texture* const tex) -> SDL_Surface_Ptr {
    const auto state = sdl_save_render_state(renderer);
    // A streaming texture cannot be a render target, so read a copy drawn into one.
    auto copy = SDL_Texture_Ptr{};
    if (!SDL_SetRenderTarget(renderer, tex)) {
        copy.reset(
            SDL_CreateTexture(renderer, tex->format, SDL_TEXTUREACCESS_TARGET, tex->w, tex->h));
        SDL_SetRenderTarget(renderer, copy.get());
        auto mode = SDL_BlendMode{};
        SDL_GetTextureBlendMode(tex, &mode);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
        SDL_RenderTexture(renderer, tex, nullptr, nullptr);
        SDL_SetTextureBlendMode(tex, mode);
    }
    auto read = SDL_Surface_Ptr(SDL_RenderReadPixels(renderer, nullptr));
    sdl_restore_render_state(renderer, state);
    return to_rgba(read.get());
}

auto same_pixels(SDL_Surface* const a, SDL_Surface* const b) -> bool {
    if (a->w != b->w || a->h != b->h) { return false; }
    const auto rows = std::views::iota(0, a->h);
    return std::ranges::all_of(rows, [&](const int y) {
        const auto* const row_a =
            static_cast<const std::byte*>(a->pixels) + static_cast<ptrdiff_t>(y) * a->pitch;
        const auto* const row_b =
            static_cast<const std::byte*>(b->pixels) + static_cast<ptrdiff_t>(y) * b->pitch;
        return std::memcmp(row_a, row_b, static_cast<size_t>(a->w) * 4) == 0;
    });
}

// defined in sdltiles.cpp with no header declaration (cata_tiles.cpp redeclares them
// the same way); set_draw_scale divides by them and only init_interface() sets them
extern int fontwidth;
extern int fontheight;

struct tile_context_fixture::impl {
    SDL_Window_Ptr window;
    GeometryRenderer_Ptr geometry;
    std::shared_ptr<cata_tiles> tiles;
    std::shared_ptr<cata_tiles> overmap_tiles;
    std::shared_ptr<cata_tiles> saved_tilecontext;
    std::shared_ptr<cata_tiles> saved_overmap_tilecontext;
    float saved_zoom = DEFAULT_TILESET_ZOOM;
    int saved_fontwidth = 0;
    int saved_fontheight = 0;
    bool saved_use_tiles = false;
    bool saved_use_tiles_overmap = false;
    bool installed_renderer = false;
    bool globals_installed = false;
};

tile_context_fixture::tile_context_fixture(const bool alias_overmap_context)
    : pimpl_(std::make_unique<impl>()) {
    pimpl_->saved_fontwidth = std::exchange(fontwidth, 8);
    pimpl_->saved_fontheight = std::exchange(fontheight, 16);
    if (!SDL_WasInit(SDL_INIT_VIDEO)) { return; }
    // dynamic_atlas creates textures through the get_sdl_renderer() global, not the
    // renderer handed to cata_tiles, so a headless one must be installed there
    if (!get_sdl_renderer()) {
        pimpl_->window.reset(SDL_CreateWindow("cata_test_tiles", 640, 480, SDL_WINDOW_HIDDEN));
        if (!pimpl_->window) { return; }
        auto renderer = SDL_Renderer_Ptr(SDL_CreateRenderer(pimpl_->window.get(), "software"));
        if (!renderer) { return; }
        set_sdl_renderer(std::move(renderer));
        pimpl_->installed_renderer = true;
    }
    // smallest shipped tileset; the tests only assert relative scale changes
    const std::vector<mod_id> no_mods;
    try {
        pimpl_->geometry = std::make_unique<DefaultGeometryRenderer>();
        pimpl_->tiles = std::make_shared<cata_tiles>(get_sdl_renderer(), pimpl_->geometry);
        pimpl_->tiles->load_tileset(
            "ASCIITiles", no_mods, /*precheck=*/false, /*force=*/true,
            /*pump_events=*/false);
        if (alias_overmap_context) {
            pimpl_->overmap_tiles = pimpl_->tiles;
        } else {
            pimpl_->overmap_tiles =
                std::make_shared<cata_tiles>(get_sdl_renderer(), pimpl_->geometry);
            pimpl_->overmap_tiles->load_tileset(
                "ASCIITiles", no_mods, /*precheck=*/false,
                /*force=*/true, /*pump_events=*/false);
        }
    } catch (const std::exception&) {
        // leave the fixture invalid; the destructor uninstalls the renderer in safe order
        return;
    }

    if (g) { pimpl_->saved_zoom = g->get_zoom(); }
    pimpl_->saved_tilecontext = std::exchange(tilecontext, pimpl_->tiles);
    pimpl_->saved_overmap_tilecontext = std::exchange(overmap_tilecontext, pimpl_->overmap_tiles);
    pimpl_->saved_use_tiles = std::exchange(use_tiles, true);
    pimpl_->saved_use_tiles_overmap = std::exchange(use_tiles_overmap, true);
    pimpl_->globals_installed = true;
    valid_ = true;
}

tile_context_fixture::~tile_context_fixture() {
    if (pimpl_->globals_installed) {
        // restore the main zoom and reset the overmap zoom (it has no getter to save)
        // while the fixture contexts are still installed so the rescale is safe
        if (g) {
            g->set_zoom(pimpl_->saved_zoom);
            g->reset_overmap_zoom();
        }
        tilecontext = std::move(pimpl_->saved_tilecontext);
        overmap_tilecontext = std::move(pimpl_->saved_overmap_tilecontext);
        use_tiles = pimpl_->saved_use_tiles;
        use_tiles_overmap = pimpl_->saved_use_tiles_overmap;
    }
    // destroy tile contexts before the renderer, and the renderer before the window
    pimpl_->overmap_tiles.reset();
    pimpl_->tiles.reset();
    if (pimpl_->installed_renderer) { set_sdl_renderer(SDL_Renderer_Ptr()); }
    fontwidth = pimpl_->saved_fontwidth;
    fontheight = pimpl_->saved_fontheight;
}

#else // TILES

// The fixture is only usable in the tiles test binary.
struct tile_context_fixture::impl {};
tile_context_fixture::tile_context_fixture(const bool /*alias_overmap_context*/) {}
tile_context_fixture::~tile_context_fixture() = default;

#endif // TILES
