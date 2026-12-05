#pragma once
#ifndef CATA_TESTS_TILE_HELPERS_H
#    define CATA_TESTS_TILE_HELPERS_H

#    include <memory>

#    if defined(TILES)
#        include "sdl/sdl_wrappers.h"

/// Copy of @p surf in RGBA32.
auto to_rgba(SDL_Surface* surf) -> SDL_Surface_Ptr;
/// Pixels of @p tex in RGBA32, read through @p renderer. Waits for every queued draw.
auto texture_pixels(SDL_Renderer* renderer, SDL_Texture* tex) -> SDL_Surface_Ptr;
/// true when two RGBA32 surfaces have the same size and pixels.
auto same_pixels(SDL_Surface* a, SDL_Surface* b) -> bool;
#    endif

/// RAII fixture: real cata_tiles contexts on a hidden-window software SDL renderer,
/// with the tiles-mode globals (tilecontext, overmap_tilecontext, use_tiles,
/// use_tiles_overmap) switched over for the test's scope and restored on destruction.
/// alias_overmap_context mirrors the stock TILES == OVERMAP_TILES shared-context setup.
class tile_context_fixture {
public:
    explicit tile_context_fixture(bool alias_overmap_context);
    ~tile_context_fixture();
    tile_context_fixture(const tile_context_fixture&) = delete;
    auto operator=(const tile_context_fixture&) -> tile_context_fixture& = delete;

    /// false when this environment cannot set up a headless tile context; WARN and bail out
    auto valid() const -> bool { return valid_; }

private:
    struct impl;
    std::unique_ptr<impl> pimpl_;
    bool valid_ = false;
};

#endif // CATA_TESTS_TILE_HELPERS_H
