#pragma once

/// Parts of loading the tileset that loading a world runs ahead of the tileset step proper.
/// Only available in builds with tiles; they do nothing while tiles are not in use.
namespace tileset_loading
{

/// Starts loading the tilesets in use (TILES and OVERMAP_TILES) on worker threads, except a
/// tileset that is loaded already. With a dynamic atlas, the base phase of the TILES tileset is
/// loaded on a worker. Without one, only the tilesheet images are decoded there. The tileset load
/// picks that work up.
auto start_ahead() -> void;
/// Drops the work started ahead that no tileset picked up. A base phase that still runs uses
/// the dropped loader, so this waits for its end.
auto discard_ahead() -> void;
/// Loads the tileset for the active world. load_tileset() then finds it loaded.
auto load_for_active_world() -> void;

} // namespace tileset_loading
