#if defined(TILES)

#    include "catch/catch.hpp"
#    include "sdl/temperature_heatmap.h"

#    include <tuple>

namespace
{

auto rgb( const SDL_Color &c ) -> std::tuple<int, int, int> { return {c.r, c.g, c.b}; }

} // namespace

/// The debug temperature overlay tints each tile from blue (cold) through white to red (hot).
/// Checks the clamped ends, the white middle and that a warmer tile is redder than a cooler one.
TEST_CASE( "temperature_heatmap_runs_from_blue_to_red", "[tiles][temperature]" )
{
    CHECK( ( rgb( temperature_heatmap_color( units::from_celsius( -30 ) ) ) == std::tuple{0, 0, 255} ) );
    CHECK( ( rgb( temperature_heatmap_color( units::from_celsius( -10 ) ) ) == std::tuple{0, 0, 255} ) );
    CHECK( ( rgb( temperature_heatmap_color( units::from_celsius( 15 ) ) ) == std::tuple{255, 255, 255} ) );
    CHECK( ( rgb( temperature_heatmap_color( units::from_celsius( 40 ) ) ) == std::tuple{255, 0, 0} ) );
    CHECK( ( rgb( temperature_heatmap_color( units::from_celsius( 60 ) ) ) == std::tuple{255, 0, 0} ) );

    const auto cool = temperature_heatmap_color( units::from_celsius( 5 ) );
    CHECK( cool.b == 255 );
    CHECK( cool.r < 255 );
    const auto warm = temperature_heatmap_color( units::from_celsius( 25 ) );
    CHECK( warm.r == 255 );
    CHECK( warm.b < 255 );
}

#endif
