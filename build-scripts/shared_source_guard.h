#pragma once

// CMake compiles each source without TILES, DYNAMIC_ATLAS or SDL_SOUND checks once into cataclysm-bn-game,
// and links it into both tiles and curses binaries.
// An error here means a shared source tests one of these macros, directly or through a header.
// Check the macro in the source itself, then configure CMake again to move it to the frontend sources.
#pragma GCC poison TILES DYNAMIC_ATLAS SDL_SOUND
