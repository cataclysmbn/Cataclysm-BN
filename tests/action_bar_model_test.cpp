#include "catch/catch.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "android_ui/action_bar_model.h"

namespace ab = action_bar;

namespace
{

auto make_screen( float w_px, float h_px, float dp, float reserved ) -> ab::screen_metrics
{
    return { .width = w_px, .height = h_px, .px_per_dp = dp, .bottom_reserved = reserved };
}

auto inside( const ab::rect &outer, const ab::rect &r ) -> bool
{
    return r.x >= outer.x - 0.01f && r.y >= outer.y - 0.01f &&
           r.x + r.w <= outer.x + outer.w + 0.01f && r.y + r.h <= outer.y + outer.h + 0.01f;
}

auto overlaps( const ab::rect &a, const ab::rect &b ) -> bool
{
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

} // namespace

TEST_CASE( "action_bar_catalogue_has_unique_ids", "[action_bar]" )
{
    std::set<std::string> seen;
    for( const ab::action_def &d : ab::catalogue() ) {
        CHECK( seen.insert( d.action_id ).second );
        CHECK( !d.label.empty() );
    }
}

TEST_CASE( "action_bar_default_config_matches_the_mockup", "[action_bar]" )
{
    const ab::config cfg = ab::default_config();
    const std::vector<std::string> main_ids = ab::ids_in_state( cfg, ab::slot_state::main_bar );
    const std::vector<std::string> expected = { "inventory", "examine", "craft", "map", "autoattack", "wield", "pickup", "pause" };
    CHECK( main_ids == expected );
    // the other essentials are reachable from the MORE menu
    for( const std::string id : { "control_vehicle", "player_data", "look", "fire", "drop", "sleep", "save" } ) {
        CHECK( ab::state_of( cfg, id ) == ab::slot_state::more_menu );
    }
}

TEST_CASE( "action_bar_normalize_repairs_a_damaged_config", "[action_bar]" )
{
    ab::config cfg;
    cfg.entries = {
        { .action_id = "map", .state = ab::slot_state::main_bar },
        { .action_id = "not_a_real_action", .state = ab::slot_state::main_bar },
        { .action_id = "map", .state = ab::slot_state::disabled },
    };
    ab::normalize( cfg );
    const auto count = std::ranges::count_if( cfg.entries, []( const ab::entry & e ) {
        return e.action_id == "map";
    } );
    CHECK( count == 1 );
    CHECK( ab::state_of( cfg, "map" ) == ab::slot_state::main_bar );
    CHECK( ab::find_def( "not_a_real_action" ) == nullptr );
    CHECK( cfg.entries.size() == ab::catalogue().size() );
    CHECK( cfg.entries.front().action_id == "map" ); // user order kept
}

TEST_CASE( "action_bar_set_state_and_move", "[action_bar]" )
{
    ab::config cfg = ab::default_config();
    CHECK( ab::set_state( cfg, "drop", ab::slot_state::main_bar ) );
    CHECK( !ab::set_state( cfg, "drop", ab::slot_state::main_bar ) );
    CHECK( ab::ids_in_state( cfg, ab::slot_state::main_bar ).back() == "drop" );

    CHECK( ab::move_entry( cfg, "drop", -1 ) );
    const auto main_ids = ab::ids_in_state( cfg, ab::slot_state::main_bar );
    CHECK( main_ids[main_ids.size() - 2] == "drop" );
    CHECK( main_ids.back() == "pause" );

    CHECK( !ab::move_entry( cfg, "inventory", -1 ) ); // already first among pinned actions
    CHECK( ab::move_entry( cfg, "inventory", 1 ) );
    CHECK( ab::ids_in_state( cfg, ab::slot_state::main_bar ).front() == "examine" );

    CHECK( ab::set_state( cfg, "map", ab::slot_state::disabled ) );
    const auto more_ids = ab::ids_in_state( cfg, ab::slot_state::main_bar );
    CHECK( std::ranges::find( more_ids, "map" ) == more_ids.end() );
}

TEST_CASE( "action_bar_state_strings_round_trip", "[action_bar]" )
{
    for( const auto s : { ab::slot_state::main_bar, ab::slot_state::more_menu, ab::slot_state::disabled } ) {
        CHECK( ab::state_from_string( ab::state_to_string( s ) ) == s );
    }
    CHECK( ab::state_from_string( "garbage" ) == ab::slot_state::more_menu );
}

TEST_CASE( "action_bar_layout_fits_common_android_screens", "[action_bar]" )
{
    struct device {
        float w;
        float h;
        float dp;
    };
    // portrait phone, small portrait phone, landscape phone, tablet
    const std::vector<device> devices = { { 1080, 2400, 3.0f }, { 720, 1280, 2.0f }, { 2400, 1080, 3.0f }, { 1600, 2560, 2.0f } };
    for( const device &d : devices ) {
        for( const int size : { 60, 100, 160 } ) {
            for( const auto al : { ab::align::left, ab::align::center, ab::align::right } ) {
                const ab::screen_metrics scr = make_screen( d.w, d.h, d.dp, 130.0f );
                const ab::style st = { .size_pct = size, .horizontal = al, .offset_px = 0.0f };
                const ab::bar_layout bl = ab::compute_bar_layout( scr, st, 8 );
                const ab::rect screen_rect = { 0, 0, d.w, d.h };
                CHECK( inside( screen_rect, bl.bar ) );
                CHECK( bl.bar.y + bl.bar.h <= d.h - 130.0f + 0.01f ); // never overlaps the shortcut strip
                CHECK( bl.buttons.size() == bl.visible_main );
                CHECK( bl.visible_main >= 1 );
                for( const ab::rect &b : bl.buttons ) {
                    CHECK( inside( bl.bar, b ) );
                    CHECK( b.w >= ab::min_touch_dp * d.dp - 0.01f );
                    CHECK( b.h >= ab::min_touch_dp * d.dp - 0.01f );
                    CHECK( !overlaps( b, bl.more_button ) );
                }
                CHECK( inside( bl.bar, bl.more_button ) );
            }
        }
    }
}

TEST_CASE( "action_bar_layout_overflows_instead_of_shrinking_below_touch_size", "[action_bar]" )
{
    const ab::screen_metrics scr = make_screen( 720, 1280, 2.0f, 0.0f );
    const ab::bar_layout bl = ab::compute_bar_layout( scr, {}, 15 );
    CHECK( bl.visible_main < 15 );
    CHECK( bl.visible_main >= 1 );
    CHECK( inside( { 0, 0, 720, 1280 }, bl.bar ) );
    for( size_t i = 1; i < bl.buttons.size(); i++ ) {
        CHECK( !overlaps( bl.buttons[i - 1], bl.buttons[i] ) );
    }
}

TEST_CASE( "action_bar_layout_alignment_and_offset", "[action_bar]" )
{
    const ab::screen_metrics scr = make_screen( 1080, 2400, 3.0f, 130.0f );
    const ab::bar_layout left = ab::compute_bar_layout( scr, { .size_pct = 100, .horizontal = ab::align::left }, 4 );
    const ab::bar_layout right = ab::compute_bar_layout( scr, { .size_pct = 100, .horizontal = ab::align::right }, 4 );
    const ab::bar_layout center = ab::compute_bar_layout( scr, { .size_pct = 100, .horizontal = ab::align::center }, 4 );
    CHECK( left.bar.x < center.bar.x );
    CHECK( center.bar.x < right.bar.x );
    const ab::bar_layout lifted = ab::compute_bar_layout( scr, { .offset_px = 100.0f }, 4 );
    CHECK( lifted.bar.y == Approx( center.bar.y - 100.0f ) );
}

TEST_CASE( "action_bar_bigger_size_gives_bigger_buttons", "[action_bar]" )
{
    const ab::screen_metrics scr = make_screen( 1440, 3000, 3.0f, 0.0f );
    const ab::bar_layout small = ab::compute_bar_layout( scr, { .size_pct = 70 }, 3 );
    const ab::bar_layout big = ab::compute_bar_layout( scr, { .size_pct = 150 }, 3 );
    CHECK( big.buttons.front().w > small.buttons.front().w );
    CHECK( big.buttons.front().h > small.buttons.front().h );
}

TEST_CASE( "action_bar_menu_is_a_two_column_scrollable_grid", "[action_bar]" )
{
    const ab::screen_metrics scr = make_screen( 1080, 2400, 3.0f, 130.0f );
    const ab::style st;
    const ab::bar_layout bl = ab::compute_bar_layout( scr, st, 8 );
    const ab::menu_layout ml = ab::compute_menu_layout( scr, st, bl, 40, false );

    CHECK( inside( { 0, 0, 1080, 2400 }, ml.panel ) );
    CHECK( ml.panel.y + ml.panel.h <= bl.bar.y ); // sits above the bar, not on top of it
    CHECK( ml.tiles.size() == 40 );
    CHECK( ml.tiles[0].y == Approx( ml.tiles[1].y ) );
    CHECK( ml.tiles[0].x < ml.tiles[1].x );
    CHECK( ml.tiles[2].y > ml.tiles[0].y );
    CHECK( ml.tiles[0].w >= ab::min_touch_dp * 3.0f );
    CHECK( ml.tiles[0].h >= ab::min_touch_dp * 3.0f );
    CHECK( ml.max_scroll > 0.0f ); // 40 actions cannot fit, so it must scroll
    CHECK( ab::clamp_scroll( ml, -50.0f ) == 0.0f );
    CHECK( ab::clamp_scroll( ml, 1e9f ) == Approx( ml.max_scroll ) );
}

TEST_CASE( "action_bar_menu_hit_testing", "[action_bar]" )
{
    const ab::screen_metrics scr = make_screen( 1080, 2400, 3.0f, 130.0f );
    const ab::style st;
    const ab::bar_layout bl = ab::compute_bar_layout( scr, st, 8 );
    const ab::menu_layout ml = ab::compute_menu_layout( scr, st, bl, 40, true );

    CHECK( ab::hit_test_menu( ml, 0, 1.0f, 1.0f ).kind == ab::hit_kind::outside );
    const ab::rect c = ml.close_button;
    CHECK( ab::hit_test_menu( ml, 0, c.x + c.w * 0.5f, c.y + c.h * 0.5f ).kind == ab::hit_kind::close );
    const ab::rect g = ml.gear_button;
    CHECK( ab::hit_test_menu( ml, 0, g.x + g.w * 0.5f, g.y + g.h * 0.5f ).kind == ab::hit_kind::gear );
    REQUIRE( ml.tool_buttons.size() == static_cast<size_t>( ab::edit_tool_count ) );
    for( int i = 0; i < ab::edit_tool_count; i++ ) {
        const ab::rect t = ml.tool_buttons[i];
        const ab::menu_hit h = ab::hit_test_menu( ml, 0, t.x + t.w * 0.5f, t.y + t.h * 0.5f );
        CHECK( h.kind == ab::hit_kind::tool );
        CHECK( h.index == i );
    }
    const ab::rect t0 = ml.tiles[0];
    const float tx = ml.viewport.x + t0.x + t0.w * 0.5f;
    const float ty = ml.viewport.y + t0.y + t0.h * 0.5f;
    CHECK( ab::hit_test_menu( ml, 0, tx, ty ) == ab::menu_hit{ .kind = ab::hit_kind::tile, .index = 0 } );
    // after scrolling by one row the same screen point lands on a later tile
    const float row = ml.tiles[2].y - ml.tiles[0].y;
    const ab::menu_hit scrolled = ab::hit_test_menu( ml, row, tx, ty );
    CHECK( scrolled.kind == ab::hit_kind::tile );
    CHECK( scrolled.index == 2 );
}

TEST_CASE( "action_bar_hit_testing_the_bar", "[action_bar]" )
{
    const ab::screen_metrics scr = make_screen( 1080, 2400, 3.0f, 130.0f );
    const ab::bar_layout bl = ab::compute_bar_layout( scr, {}, 5 );
    for( size_t i = 0; i < bl.buttons.size(); i++ ) {
        const ab::rect &b = bl.buttons[i];
        CHECK( ab::hit_test_bar( bl, b.x + b.w * 0.5f, b.y + b.h * 0.5f ) == static_cast<int>( i ) );
    }
    const ab::rect &m = bl.more_button;
    CHECK( ab::hit_test_bar( bl, m.x + m.w * 0.5f, m.y + m.h * 0.5f ) == ab::more_button_hit );
    CHECK( ab::hit_test_bar( bl, 1.0f, 1.0f ) == -1 );
}
