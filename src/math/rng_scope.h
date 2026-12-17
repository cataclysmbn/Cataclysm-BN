#pragma once

#include "rng.h"

/// This thread's engine for presentation: redraws, animations, sound effects and loading images.
/// It is seeded from the clock. Curses and tiles draw different things a different number of
/// times. Open `rng_scope(rng_gfx_engine())` around such draws, so that the game engine gives the
/// same numbers in both clients.
auto rng_gfx_engine() -> cata_default_random_engine&;

/// While it lives, rng() and the other draws on this thread use an engine seeded with `seed`, or
/// `source`. Outside a scope, the main thread draws from the main engine and a worker thread from
/// its own engine, see rng_set_worker_seed(). Seed work for another thread from its input, such as
/// a location, so that the result is the same on any thread.
class rng_scope {
public:
    explicit rng_scope(unsigned int seed);
    explicit rng_scope(cata_default_random_engine& source);
    ~rng_scope();
    rng_scope(const rng_scope&) = delete;
    auto operator=(const rng_scope&) -> rng_scope& = delete;

private:
    cata_default_random_engine* previous;
    cata_default_random_engine engine;
};
