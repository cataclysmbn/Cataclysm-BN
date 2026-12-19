#pragma once

#if defined(TILES)

#    include "sdl/sdl_wrappers.h"

#    include <functional>
#    include <optional>
#    include <string>
#    include <unordered_map>
#    include <vector>

class texture;

namespace detail {
class texture_packer {
protected:
    SDL_Rect bounds;
    explicit texture_packer(const SDL_Rect& bounds): bounds(bounds) {}

public:
    virtual auto pack(uint32_t w, uint32_t h) -> std::optional<SDL_Rect> = 0;
    /// True once pack() fails for every size.
    virtual auto full() const -> bool = 0;
    virtual ~texture_packer() = 0;
};
} // namespace detail

using atlas_texture = std::pair<SDL_Texture_SharedPtr, SDL_Rect>;

/// A sprite of a dynamic_atlas: the index of its sheet and its rectangle in that sheet.
/// Valid before the sheet has its texture.
struct atlas_sprite {
    int sheet;
    SDL_Rect rect;
};

class dynamic_atlas {
public:
    struct sprite_sheet {
        /// Empty until end_batch or create_sprite makes it on the main thread.
        SDL_Texture_SharedPtr texture;
        /// CPU copy of the whole sheet: atlas_width x atlas_height pixels in
        /// sdl_color_pixel_format, 64 MiB for a 4096 x 4096 sheet. create_sprite writes every
        /// sprite here, inside a batch and outside one. Tinted sprites and UV warps read their
        /// source pixels from it, because a GPU readback waits for every queued draw.
        SDL_Surface_Ptr surface;
        std::unique_ptr<detail::texture_packer> packer;
        int atlas_width;
        int atlas_height;
        /// true when texture is older than surface. Only a sprite made inside a batch sets it:
        /// end_batch uploads the whole surface to texture and sets it back to false.
        bool dirty;
    };
    using sprite_callback = std::function<void(SDL_Surface*, const SDL_Rect*)>;
    struct sprite_options {
        int width;
        int height;
        /// Key for find_sprite.
        std::optional<size_t> id = std::nullopt;
        /// Draws the sprite into the given rectangle of the given surface.
        sprite_callback blit;
    };

    dynamic_atlas()
        : max_atlas_width(0),
          max_atlas_height(0),
          hint_sprite_width(0),
          hint_sprite_height(0),
          is_batching(false) {}
    dynamic_atlas(const int w, const int h, const int sw = 0, const int sh = 0)
        : max_atlas_width(w),
          max_atlas_height(h),
          hint_sprite_width(sw),
          hint_sprite_height(sh),
          is_batching(false) {}

    auto find_sprite(size_t id) -> std::optional<atlas_texture>;
    auto create_sprite(int w, int h, const std::optional<size_t>& id, const sprite_callback&)
        -> atlas_texture;
    auto get_or_create_sprite(int w, int h, const std::optional<size_t>& id, const sprite_callback&)
        -> atlas_texture;
    /// Like get_or_create_sprite, but writes only the CPU copy and calls only renderer functions
    /// that SDL allows on any thread: safe on a worker thread while no other thread uses the
    /// atlas. Inside a batch only: end_batch makes the textures of new sheets and uploads the
    /// sprites.
    auto place_sprite(const sprite_options& opts) -> atlas_sprite;
    /// The texture and rectangle of @p sprite. The texture is empty until its sheet has one.
    auto sprite_texture(const atlas_sprite& sprite) const -> atlas_texture;

    /// Finds the CPU copy of @p tex, to read its pixels without a GPU readback.
    /// For a sprite of this atlas, returns true, the surface of its whole sheet, and the
    /// sprite's rectangle inside that surface. For any other texture, returns false, nullptr
    /// and an empty rectangle.
    /// Example: `auto [found, surf, rect] = atlas.readback_find( tex );` then, if found,
    /// `SDL_BlitSurface( surf, &rect, dst, nullptr );` draws only that sprite onto `dst`.
    auto readback_find(const texture& tex) -> std::tuple<bool, SDL_Surface*, SDL_Rect>;
    void readback_dump(const std::string& s);

    void start_batch();
    /// Creates the missing sheet textures and uploads the sheets written in the batch.
    void end_batch();

    auto get_staging_area(int width, int height)
        -> std::tuple<SDL_Texture*, SDL_Surface*, SDL_Rect>;

    auto begin() const { return sheets.begin(); }
    auto end() const { return sheets.end(); }

private:
    struct staging_area {
        SDL_Surface_Ptr surf;
        SDL_Texture_Ptr tex;
    };

    auto find_sheet(const SDL_Texture_SharedPtr& tex) -> sprite_sheet*;
    auto allocate_sprite_internal(int w, int h) -> atlas_sprite;
    /// Creates the textures of the sheets that have none. Main thread only.
    auto create_textures() -> void;
    auto update_staging_area(staging_area& staging, int width, int height) const
        -> std::tuple<SDL_Texture*, SDL_Surface*, SDL_Rect>;
    std::vector<sprite_sheet> sheets;
    /// Index into sheets for each sheet texture. The software renderer makes one sheet per sprite.
    std::unordered_map<const SDL_Texture*, int> sheet_indices;
    /// Sheets before this index are full, so new sprites skip them.
    size_t first_open_sheet = 0;
    /// Sheets before this index have their texture.
    size_t first_sheet_without_texture = 0;
    std::unordered_map<size_t, atlas_sprite> sprite_ids;

    staging_area user_staging;
    staging_area local_staging;

    int max_atlas_width;
    int max_atlas_height;
    int hint_sprite_width;
    int hint_sprite_height;
    bool is_batching;
};

#endif
