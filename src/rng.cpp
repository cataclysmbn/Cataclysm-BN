#include "rng.h"
#include "weighted_list.h"

#include <cmath>
#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <utility>

#include "calendar.h"
#include "cata_utility.h"
#include "math/rng_seed.h"
#include "units.h"

unsigned int rng_bits()
{
    // Whole uint range.
    static std::uniform_int_distribution<unsigned int> rng_uint_dist;
    return rng_uint_dist( rng_get_engine() );
}

int rng( int lo, int hi )
{
    static std::uniform_int_distribution<int> rng_int_dist;
    if( lo > hi ) {
        std::swap( lo, hi );
    }
    return rng_int_dist( rng_get_engine(), std::uniform_int_distribution<>::param_type( lo, hi ) );
}

double rng_float( double lo, double hi )
{
    static std::uniform_real_distribution<double> rng_real_dist;
    if( lo > hi ) {
        std::swap( lo, hi );
    }
    return rng_real_dist( rng_get_engine(), std::uniform_real_distribution<>::param_type( lo, hi ) );
}

units::angle random_direction()
{
    return rng_float( 0_pi_radians, 2_pi_radians );
}

double normal_roll( double mean, double stddev )
{
    // std::normal_distribution requires stddev > 0
    if( stddev <= 0.0 ) {
        return mean;
    }
    // Make a new distribution for each roll. A std::normal_distribution makes two values at a time
    // and keeps the second for its next roll, which can be on another engine or thread.
    return std::normal_distribution<double>( mean, stddev )( rng_get_engine() );
}

double exponential_roll( double lambda )
{
    static std::exponential_distribution<double> rng_exponential_dist;
    return rng_exponential_dist( rng_get_engine(),
                                 std::exponential_distribution<>::param_type( lambda ) );
}

double rng_exponential( double min, double mean )
{
    const double adjusted_mean = mean - min;
    if( adjusted_mean <= 0.0 ) {
        return 0.0;
    }
    // lambda = 1 / mean
    return min + exponential_roll( 1.0 / adjusted_mean );
}

bool one_in( int chance )
{
    return ( chance <= 1 || rng( 0, chance - 1 ) == 0 );
}

bool one_turn_in( const time_duration &duration )
{
    return one_in( to_turns<int>( duration ) );
}

bool x_in_y( double x, double y )
{
    return rng_float( 0.0, 1.0 ) <= x / y;
}

bool check( units::probability p )
{
    return rng( 0, 1000000 - 1 ) < units::to_one_in_million( p );
}

int dice( int number, int sides )
{
    int ret = 0;
    for( int i = 0; i < number; i++ ) {
        ret += rng( 1, sides );
    }
    return ret;
}

// probabilistically round a double to an int
// 1.3 has a 70% chance of rounding to 1, 30% chance to 2.
int roll_remainder( double value )
{
    double integ;
    double frac = modf( value, &integ );
    if( value > 0.0 && value > integ && x_in_y( frac, 1.0 ) ) {
        integ++;
    } else if( value < 0.0 && value < integ && x_in_y( -frac, 1.0 ) ) {
        integ--;
    }

    return integ;
}

// http://www.cse.yorku.ca/~oz/hash.html
// for world seeding.
int djb2_hash( const unsigned char *input )
{
    unsigned int hash = 5381;
    unsigned char c = *input++;
    while( c != '\0' ) {
        hash = ( ( hash << 5 ) + hash ) + c; /* hash * 33 + c */
        c = *input++;
    }
    return hash;
}

double rng_normal( double lo, double hi )
{
    if( lo > hi ) {
        std::swap( lo, hi );
    }

    const double stddev = ( hi - lo ) / 4;
    double val = normal_roll( ( hi + lo ) / 2, stddev );
    return clamp( val, lo, hi );
}

// Main-thread global engine (default, time-seeded).
static cata_default_random_engine &main_rng_engine()
{
    // NOLINTNEXTLINE(cata-determinism)
    static cata_default_random_engine eng(
        std::chrono::high_resolution_clock::now().time_since_epoch().count() );
    return eng;
}

auto rng_gfx_engine() -> cata_default_random_engine & // *NOPAD*
{
    // NOLINTNEXTLINE(cata-determinism)
    static thread_local auto eng = cata_default_random_engine(
                                       std::chrono::high_resolution_clock::now().time_since_epoch().count() );
    return eng;
}

// Per-worker-thread engine.
// NOLINTNEXTLINE(cata-determinism)
static thread_local cata_default_random_engine tl_worker_engine;
namespace
{
// This thread's engine when it is not the main engine: the worker engine or an rng_scope's.
thread_local auto *tl_engine = static_cast<cata_default_random_engine *>( nullptr );
} // namespace

cata_default_random_engine &rng_get_engine()
{
    return tl_engine != nullptr ? *tl_engine : main_rng_engine();
}

void rng_set_engine_seed( unsigned int seed )
{
    if( seed != 0 ) {
        main_rng_engine().seed( seed );
    }
}

void rng_set_worker_seed( unsigned int seed )
{
    tl_worker_engine.seed( seed );
    tl_engine = &tl_worker_engine;
}

auto rng_peek() -> unsigned int
{
    // NOLINTNEXTLINE(cata-determinism)
    auto engine = main_rng_engine();
    return engine();
}

// NOLINTNEXTLINE(cata-determinism)
rng_scope::rng_scope( unsigned int seed ) : previous( tl_engine ), engine( seed )
{
    tl_engine = &engine;
}

// NOLINTNEXTLINE(cata-determinism)
rng_scope::rng_scope( cata_default_random_engine &source ) : previous( tl_engine )
{
    tl_engine = &source;
}

rng_scope::~rng_scope()
{
    tl_engine = previous;
}

auto splitmix64( std::uint64_t x ) -> std::uint64_t
{
    x += 0x9e3779b97f4a7c15;
    x = ( x ^ ( x >> 30 ) ) * 0xbf58476d1ce4e5b9;
    x = ( x ^ ( x >> 27 ) ) * 0x94d049bb133111eb;
    return x ^ ( x >> 31 );
}

auto rng_seed( const rng_seed_options &opts ) -> unsigned int
{
    const auto mix = []( std::uint64_t h, std::uint64_t v ) { return splitmix64( h + v ); };
    auto h = mix( opts.seed, 0 );
    for( const auto c : opts.dimension ) {
        h = mix( h, static_cast<unsigned char>( c ) );
    }
    for( const auto v : { opts.pos.x, opts.pos.y, opts.pos.z } ) {
        h = mix( h, static_cast<std::uint32_t>( v ) );
    }
    return static_cast<unsigned int>( h );
}

namespace weighted_list_detail
{
unsigned int gen_rand_i()
{
    return rng_bits();
}
} // namespace weighted_list_detail
