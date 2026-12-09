#if defined(TILES) && defined(DYNAMIC_ATLAS)

#    include "cata_tiles.h"
#    include "catch/catch.hpp"
#    include "sdl/dynamic_atlas.h"
#    include "sdl/sdl_wrappers.h"
#    include "sdl_utils.h"
#    include "sdltiles.h"
#    include "tile_helpers.h"

#    include <SDL3/SDL.h>
#    include <algorithm>
#    include <chrono>
#    include <cstdint>
#    include <cstdio>
#    include <cstdlib>
#    include <cstring>
#    include <map>
#    include <ranges>
#    include <set>
#    include <string>
#    include <vector>

namespace {

/// Number of distinct RGBA values in the CPU copy of the sheet region that holds @p tex.
auto distinct_colors(dynamic_atlas& atlas, const texture& tex) -> size_t {
    const auto [found, sheet, rect] = atlas.readback_find(tex);
    REQUIRE(found);
    REQUIRE(sheet != nullptr);
    const auto rgba = to_rgba(sheet);
    const auto* const pixels = static_cast<const std::uint8_t*>(rgba->pixels);
    auto colors = std::set<std::uint32_t>{};
    for (auto y = rect.y; y < rect.y + rect.h; ++y) {
        for (auto x = rect.x; x < rect.x + rect.w; ++x) {
            auto value = std::uint32_t{};
            std::memcpy(&value, pixels + y * rgba->pitch + x * 4, sizeof(value));
            colors.insert(value);
        }
    }
    return colors.size();
}

/// View of the pixels of RGBA32 surface @p surf inside @p rect, without a copy.
auto pixels_in(const SDL_Surface_Ptr& surf, const SDL_Rect& rect) -> SDL_Surface_Ptr {
    auto* const first =
        static_cast<std::uint8_t*>(surf->pixels) + rect.y * surf->pitch + rect.x * 4;
    return SDL_Surface_Ptr(
        SDL_CreateSurfaceFrom(rect.w, rect.h, SDL_PIXELFORMAT_RGBA32, first, surf->pitch));
}

/// Checks that each sprite in @p sprites has the same pixels in the atlas CPU copy as in its GPU
/// sheet. Reads each sheet back from the GPU once.
auto check_cpu_copy_equals_gpu(dynamic_atlas& atlas, const std::vector<const texture*>& sprites)
    -> void {
    auto sheets = std::map<SDL_Surface*, std::pair<SDL_Surface_Ptr, SDL_Surface_Ptr>>{};
    for (const auto* const tex : sprites) {
        const auto [found, sheet, rect] = atlas.readback_find(*tex);
        REQUIRE(found);
        REQUIRE(sheet != nullptr);
        auto& [cpu, gpu] = sheets[sheet];
        if (!cpu) {
            const auto it = std::ranges::find_if(atlas, [&](const auto& s) {
                return s.surface.get() == sheet;
            });
            cpu = to_rgba(sheet);
            gpu = texture_pixels(get_sdl_renderer().get(), it->texture.get());
        }
        CHECK(same_pixels(pixels_in(cpu, rect).get(), pixels_in(gpu, rect).get()));
    }
}

/// Installs the SDL renderer named @p kind ("software", "opengl", ...) on a hidden window as the
/// global SDL renderer while it lives. "gpu" makes an offscreen SDL GPU renderer instead.
/// valid() is false when a renderer is already installed or this machine cannot make one.
class renderer_scope {
public:
    explicit renderer_scope(const std::string& kind) {
        if (get_sdl_renderer() || !SDL_WasInit(SDL_INIT_VIDEO)) { return; }
        auto renderer = SDL_Renderer_Ptr{};
        if (kind == "gpu") {
            renderer.reset(SDL_CreateGPURenderer(nullptr, nullptr));
        } else {
            window_.reset(SDL_CreateWindow("cata_test_atlas", 64, 64, SDL_WINDOW_HIDDEN));
            if (window_) { renderer.reset(SDL_CreateRenderer(window_.get(), kind.c_str())); }
        }
        if (!renderer) { return; }
        set_sdl_renderer(std::move(renderer));
        installed_ = true;
    }
    ~renderer_scope() {
        if (installed_) { set_sdl_renderer(SDL_Renderer_Ptr()); }
    }
    renderer_scope(const renderer_scope&) = delete;
    auto operator=(const renderer_scope&) -> renderer_scope& = delete;

    auto valid() const -> bool { return installed_; }

private:
    SDL_Window_Ptr window_;
    bool installed_ = false;
};

} // namespace

/// Checks the CPU copy of the tile atlas that tinted sprites are built from.
/// Builds the "unknown" tile sprite at brightness 1.0 and at 64 values from 0.30 to 0.93, on the
/// software renderer and on an offscreen GPU renderer when this machine has one. A dimmed sprite
/// has as many distinct colors as the source sprite. A sprite built from a missed lookup is one
/// flat magenta color. Every built sprite has the same pixels in the CPU copy as on the GPU.
TEST_CASE("tinted_sprite_build_keeps_atlas_cpu_copy_equal_to_gpu", "[tiles]") {
    const auto kind = GENERATE(as<std::string>{}, "software", "gpu");
    const auto renderer = renderer_scope(kind);
    const auto fixture = tile_context_fixture(/*alias_overmap_context=*/true);
    if (!renderer.valid() || !fixture.valid()) {
        WARN("skipped: this environment cannot set up a headless " << kind << " tile context");
        return;
    }
    const auto& ts = *tilecontext->current_tileset();
    auto& atlas = *ts.texture_atlas();

    const auto* const unknown = ts.find_tile_type("unknown");
    REQUIRE(unknown != nullptr);
    const auto* const sprites = unknown->sprite.fg.pick(0);
    REQUIRE((sprites != nullptr && !sprites->empty()));
    const auto build = [&](const float brightness) {
        auto tint = tint_config{};
        tint.brightness = brightness;
        const auto built =
            ts.get_or_default(sprites->front(), TILESET_NO_MASK, tileset_fx_type::none, tint);
        REQUIRE(built.tex != nullptr);
        return built.tex;
    };
    const auto* const source = build(1.0f);
    auto built = std::vector<const texture*>{source};
    for (auto i = 0; i < 64; ++i) { built.push_back(build(0.30f + 0.01f * i)); }

    REQUIRE(distinct_colors(atlas, *source) > 1);
    CHECK(distinct_colors(atlas, *built[8]) == distinct_colors(atlas, *source));
    check_cpu_copy_equals_gpu(atlas, built);
}

/// Checks that the atlas CPU copy holds every sprite with the same pixels as the GPU sheets.
/// The atlas has 64 x 64 sheets and 16 x 16 sprites, so a GPU sheet holds 16 sprites and the
/// software renderer makes one sheet per sprite. Makes 20 sprites outside a batch, 20 inside a
/// batch and 20 outside again: on the GPU renderer that fills 4 sheets, and the batch writes into a
/// sheet made before it. Sprite n is one flat color (n, 255 - n, 7n). Each sprite has its color in
/// the CPU copy and the same pixels on the GPU. A texture from outside the atlas is not found.
TEST_CASE("atlas_cpu_copy_matches_gpu_for_sprites_made_inside_and_outside_a_batch", "[tiles]") {
    const auto kind = GENERATE(as<std::string>{}, "software", "gpu");
    const auto renderer = renderer_scope(kind);
    if (!renderer.valid()) {
        WARN("skipped: this environment cannot make a headless " << kind << " renderer");
        return;
    }
    auto atlas = dynamic_atlas(64, 64, 16, 16);
    auto made = std::vector<texture>{};
    const auto make = [&](const int count) {
        for (auto i = 0; i < count; ++i) {
            const auto n = static_cast<Uint8>(made.size());
            const auto [tex, rect] = atlas.create_sprite(
                16, 16, std::nullopt, [&](SDL_Surface* const surf, const SDL_Rect* const dst) {
                    SDL_FillSurfaceRect(surf, dst, SDL_MapSurfaceRGBA(surf, n, 255 - n, n * 7, 255));
                });
            made.emplace_back(tex, rect);
        }
    };
    make(20);
    atlas.start_batch();
    make(20);
    atlas.end_batch();
    make(20);
    if (kind == "gpu") { CHECK(std::ranges::distance(atlas) == 4); }

    for (auto n = 0; n < static_cast<int>(made.size()); ++n) {
        const auto [found, sheet, rect] = atlas.readback_find(made[n]);
        REQUIRE(found);
        REQUIRE(sheet != nullptr);
        auto r = Uint8{};
        auto g = Uint8{};
        auto b = Uint8{};
        auto a = Uint8{};
        SDL_ReadSurfacePixel(sheet, rect.x + 15, rect.y + 15, &r, &g, &b, &a);
        CHECK(r == n);
        CHECK(g == 255 - n);
        CHECK(b == static_cast<Uint8>(n * 7));
    }
    check_cpu_copy_equals_gpu(
        atlas,
        made | std::views::transform([](const auto& t) {
            return &t;
        }) | std::ranges::to<std::vector>());

    const auto outside = SDL_Texture_SharedPtr(
        CreateTexture(get_sdl_renderer(), sdl_color_pixel_format, SDL_TEXTUREACCESS_TARGET, 16, 16));
    const auto [found, sheet, rect] = atlas.readback_find(texture(outside, SDL_Rect{0, 0, 16, 16}));
    CHECK_FALSE(found);
    CHECK(sheet == nullptr);
    CHECK(rect.w == 0);
}

/// Checks sprites placed while their sheet has no texture yet. A tileset can then place its
/// sprites on a worker thread, where no renderer call is allowed, and create the sheet textures on
/// the main thread in end_batch. Places 20 sprites of 16 x 16 inside a batch, into 2 sheets of
/// 64 x 64 on the gpu renderer. On the software renderer each sprite gets a sheet of its own, so
/// the test checks the sheet count on gpu only. Sprite n is one flat color (n, 255 - n, 7n). No
/// sheet has a texture before end_batch. After it, each sprite has the texture of its own sheet and
/// the placed rectangle, its color is in the CPU copy, and the GPU sheet has the same pixels.
TEST_CASE(
    "atlas_sprites_placed_before_their_sheet_has_a_texture_resolve_after_the_batch", "[tiles]") {
    const auto kind = GENERATE(as<std::string>{}, "software", "gpu");
    const auto renderer = renderer_scope(kind);
    if (!renderer.valid()) {
        WARN("skipped: this environment cannot make a headless " << kind << " renderer");
        return;
    }
    auto atlas = dynamic_atlas(64, 64, 16, 16);
    atlas.start_batch();
    auto placed = std::vector<atlas_sprite>{};
    for (auto i = 0; i < 20; ++i) {
        const auto n = static_cast<Uint8>(i);
        placed.push_back(atlas.place_sprite({
            .width = 16,
            .height = 16,
            .blit =
                [&](SDL_Surface* const surf, const SDL_Rect* const dst) {
                    SDL_FillSurfaceRect(surf, dst, SDL_MapSurfaceRGBA(surf, n, 255 - n, n * 7, 255));
                },
        }));
    }
    CHECK(std::ranges::none_of(atlas, [](const auto& s) { return s.texture != nullptr; }));
    atlas.end_batch();
    if (kind == "gpu") { CHECK(std::ranges::distance(atlas) == 2); }

    auto made = std::vector<texture>{};
    for (auto n = 0; n < static_cast<int>(placed.size()); ++n) {
        const auto [tex, rect] = atlas.sprite_texture(placed[n]);
        const auto& sheet = *std::ranges::next(atlas.begin(), placed[n].sheet);
        REQUIRE(tex != nullptr);
        CHECK(tex == sheet.texture);
        CHECK(rect == placed[n].rect);
        made.emplace_back(tex, rect);
        const auto [found, surf, found_rect] = atlas.readback_find(made.back());
        REQUIRE(found);
        CHECK(surf == sheet.surface.get());
        CHECK(found_rect == rect);
        auto r = Uint8{};
        auto g = Uint8{};
        auto b = Uint8{};
        auto a = Uint8{};
        SDL_ReadSurfacePixel(surf, rect.x + 15, rect.y + 15, &r, &g, &b, &a);
        CHECK(r == n);
        CHECK(g == 255 - n);
        CHECK(b == static_cast<Uint8>(n * 7));
    }
    check_cpu_copy_equals_gpu(
        atlas,
        made | std::views::transform([](const auto& t) {
            return &t;
        }) | std::ranges::to<std::vector>());
}

/// Benchmark for many distinct tinted sprites. Loads UltimateCataclysm on the renderer named by
/// PROFILE_RENDERER (default "gpu", the offscreen SDL GPU renderer). Each frame draws 2000 sprites
/// into a 1920 x 1080 target, builds 50 new tinted sprites and submits the frame. Tinted sprite k
/// tints source sprite k % sources with color c * (37, 91, 173), c = k / sources + 1. PROFILE_TINTS
/// (default 20000) sets the number of tinted sprites. Prints the time spent in get_or_default, the
/// total time including the final GPU wait and the sheets added. Then checks that every built
/// sprite has the same pixels in the CPU copy as on the GPU.
TEST_CASE("build_many_tinted_sprites_benchmark", "[.][benchmark]") {
    using clock = std::chrono::steady_clock;
    const auto* const kind = std::getenv("PROFILE_RENDERER");
    const auto renderer = renderer_scope(kind ? kind : "gpu");
    REQUIRE(renderer.valid());
    const auto fixture = tile_context_fixture(/*alias_overmap_context=*/true);
    REQUIRE(fixture.valid());
    tilecontext->load_tileset(
        "UltimateCataclysm", {}, /*precheck=*/false, /*force=*/true, /*pump_events=*/false);
    const auto& ts = *tilecontext->current_tileset();
    auto& atlas = *ts.texture_atlas();
    const auto& r = get_sdl_renderer();

    auto sources = std::vector<int>{};
    auto source_textures = std::vector<const texture*>{};
    for (auto i = 0; i < 65536; ++i) {
        const auto found = ts.get_or_default(i, TILESET_NO_MASK, tileset_fx_type::none);
        if (found.tex == nullptr) { continue; }
        sources.push_back(i);
        source_textures.push_back(found.tex);
    }
    REQUIRE(!sources.empty());

    const auto* const tints_env = std::getenv("PROFILE_TINTS");
    const auto tints = tints_env ? std::stoi(tints_env) : 20000;
    constexpr auto per_frame = 50;
    constexpr auto draws_per_frame = 2000;
    const auto frame = SDL_Texture_Ptr(
        SDL_CreateTexture(r.get(), sdl_color_pixel_format, SDL_TEXTUREACCESS_TARGET, 1920, 1080));
    const auto sheets_before = std::ranges::distance(atlas);
    auto built = std::vector<const texture*>{};
    auto build_time = clock::duration{};
    const auto start = clock::now();
    for (auto first = 0; first < tints; first += per_frame) {
        SDL_SetRenderTarget(r.get(), frame.get());
        for (auto d = 0; d < draws_per_frame; ++d) {
            const auto dst = SDL_Rect{(d % 60) * 32, (d / 60 % 34) * 32, 32, 32};
            source_textures[(first + d) % source_textures.size()]->render_copy(r, &dst);
        }
        for (auto k = first; k < std::min(first + per_frame, tints); ++k) {
            const auto c = static_cast<int>(k / sources.size()) + 1;
            const auto tint = tint_config(
                SDL_Color{static_cast<Uint8>(c * 37), static_cast<Uint8>(c * 91),
                          static_cast<Uint8>(c * 173), 255});
            const auto t0 = clock::now();
            const auto result = ts.get_or_default(
                sources[k % sources.size()], TILESET_NO_MASK, tileset_fx_type::none, tint);
            build_time += clock::now() - t0;
            REQUIRE(result.tex != nullptr);
            built.push_back(result.tex);
        }
        SDL_SetRenderTarget(r.get(), nullptr);
        SDL_RenderPresent(r.get());
    }
    // Wait for the GPU to finish every submitted frame.
    SDL_SetRenderTarget(r.get(), frame.get());
    const auto pixel = SDL_Rect{0, 0, 1, 1};
    SDL_DestroySurface(SDL_RenderReadPixels(r.get(), &pixel));
    SDL_SetRenderTarget(r.get(), nullptr);
    const auto ms = [](const clock::duration d) {
        return std::chrono::duration<double, std::milli>(d).count();
    };
    std::printf(
        "tint_stress renderer=%s tints=%d sources=%zu build_ms=%.1f total_ms=%.1f sheets_before=%td "
        "sheets_added=%td\n",
        SDL_GetRendererName(r.get()), tints, sources.size(), ms(build_time),
        ms(clock::now() - start), sheets_before, std::ranges::distance(atlas) - sheets_before);
    check_cpu_copy_equals_gpu(atlas, built);
}

#endif // TILES && DYNAMIC_ATLAS
