#include "android_ui/action_bar_model.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace action_bar
{

namespace
{

struct catalogue_item {
    action_def def;
    slot_state default_state;
};

/// Only actions that have a default keybinding in the DEFAULTMODE category of keybindings.json.
/// The first 15 are the "essential" actions; the first 8 of them are pinned by default.
auto build_catalogue() -> std::vector<catalogue_item>
{
    using s = slot_state;
    return {
        { { "inventory", "Inv", icon::inventory }, s::main_bar },
        { { "examine", "Examine", icon::examine }, s::main_bar },
        { { "craft", "Craft", icon::craft }, s::main_bar },
        { { "map", "Map", icon::map }, s::main_bar },
        { { "autoattack", "Attack", icon::attack }, s::main_bar },
        { { "wield", "Wield", icon::wield }, s::main_bar },
        { { "pickup", "Pick Up", icon::pickup }, s::main_bar },
        { { "pause", "Wait", icon::wait }, s::main_bar },
        { { "control_vehicle", "Vehicle", icon::vehicle }, s::more_menu },
        { { "player_data", "Character", icon::character }, s::more_menu },
        { { "look", "Look", icon::look }, s::more_menu },
        { { "fire", "Fire/Aim", icon::fire }, s::more_menu },
        { { "drop", "Drop", icon::drop }, s::more_menu },
        { { "sleep", "Sleep", icon::sleep }, s::more_menu },
        { { "save", "Save&Quit", icon::save }, s::more_menu },
        { { "wait", "Rest", icon::wait }, s::more_menu },
        { { "eat", "Eat", icon::none }, s::more_menu },
        { { "wear", "Wear", icon::none }, s::more_menu },
        { { "take_off", "Take Off", icon::none }, s::more_menu },
        { { "apply", "Apply", icon::none }, s::more_menu },
        { { "read", "Read", icon::none }, s::more_menu },
        { { "reload_item", "Reload", icon::none }, s::more_menu },
        { { "unload", "Unload", icon::none }, s::more_menu },
        { { "throw", "Throw", icon::none }, s::more_menu },
        { { "open", "Open", icon::none }, s::more_menu },
        { { "close", "Close", icon::none }, s::more_menu },
        { { "smash", "Smash", icon::none }, s::more_menu },
        { { "butcher", "Butcher", icon::none }, s::more_menu },
        { { "pickup_all", "Pick Up All", icon::none }, s::more_menu },
        { { "grab", "Grab", icon::none }, s::more_menu },
        { { "haul", "Haul", icon::none }, s::more_menu },
        { { "jump", "Jump", icon::none }, s::more_menu },
        { { "peek", "Peek", icon::none }, s::more_menu },
        { { "chat", "Chat", icon::none }, s::more_menu },
        { { "advinv", "Adv. Inv", icon::none }, s::more_menu },
        { { "construct", "Construct", icon::none }, s::more_menu },
        { { "disassemble", "Disassemble", icon::none }, s::more_menu },
        { { "recraft", "Recraft", icon::none }, s::more_menu },
        { { "cast_spell", "Cast", icon::none }, s::more_menu },
        { { "bionics", "Bionics", icon::none }, s::more_menu },
        { { "mutations", "Mutations", icon::none }, s::more_menu },
        { { "sort_armor", "Armor", icon::none }, s::more_menu },
        { { "morale", "Morale", icon::none }, s::more_menu },
        { { "messages", "Messages", icon::none }, s::more_menu },
        { { "missions", "Missions", icon::none }, s::more_menu },
        { { "factions", "Factions", icon::none }, s::more_menu },
        { { "zones", "Zones", icon::none }, s::more_menu },
        { { "loot", "Loot", icon::none }, s::more_menu },
        { { "help", "Help", icon::none }, s::more_menu },
    };
}

auto items() -> const std::vector<catalogue_item> & // *NOPAD*
{
    static const auto all = build_catalogue();
    return all;
}

auto find_entry( const config &cfg, std::string_view id ) -> std::vector<entry>::const_iterator
{
    return std::ranges::find_if( cfg.entries, [&]( const entry & e ) {
        return e.action_id == id;
    } );
}

auto clamp_size( int pct ) -> float
{
    return static_cast<float>( std::clamp( pct, 60, 160 ) ) / 100.0f;
}

} // namespace

auto catalogue() -> const std::vector<action_def> & // *NOPAD*
{
    static const auto defs = [] {
        std::vector<action_def> out;
        for( const catalogue_item &it : items() ) {
            out.push_back( it.def );
        }
        return out;
    }();
    return defs;
}

auto find_def( std::string_view action_id ) -> const action_def * // *NOPAD*
{
    const auto &defs = catalogue();
    const auto it = std::ranges::find_if( defs, [&]( const action_def & d ) {
        return d.action_id == action_id;
    } );
    return it == defs.end() ? nullptr : &*it;
}

auto default_config() -> config
{
    config cfg;
    for( const catalogue_item &it : items() ) {
        cfg.entries.push_back( { .action_id = it.def.action_id, .state = it.default_state } );
    }
    return cfg;
}

auto normalize( config &cfg ) -> void
{
    std::vector<entry> clean;
    for( const entry &e : cfg.entries ) {
        const bool known = find_def( e.action_id ) != nullptr;
        const bool dup = std::ranges::any_of( clean, [&]( const entry & c ) {
            return c.action_id == e.action_id;
        } );
        if( known && !dup ) {
            clean.push_back( e );
        }
    }
    for( const catalogue_item &it : items() ) {
        const bool present = std::ranges::any_of( clean, [&]( const entry & c ) {
            return c.action_id == it.def.action_id;
        } );
        if( !present ) {
            clean.push_back( { .action_id = it.def.action_id, .state = slot_state::more_menu } );
        }
    }
    cfg.entries = std::move( clean );
}

auto ids_in_state( const config &cfg, slot_state state ) -> std::vector<std::string>
{
    std::vector<std::string> out;
    for( const entry &e : cfg.entries ) {
        if( e.state == state ) {
            out.push_back( e.action_id );
        }
    }
    return out;
}

auto state_of( const config &cfg, std::string_view action_id ) -> slot_state
{
    const auto it = find_entry( cfg, action_id );
    return it == cfg.entries.end() ? slot_state::disabled : it->state;
}

auto set_state( config &cfg, std::string_view action_id, slot_state state ) -> bool
{
    for( entry &e : cfg.entries ) {
        if( e.action_id == action_id ) {
            const bool changed = e.state != state;
            e.state = state;
            return changed;
        }
    }
    return false;
}

auto move_entry( config &cfg, std::string_view action_id, int delta ) -> bool
{
    if( delta == 0 ) {
        return false;
    }
    const auto found = std::ranges::find_if( cfg.entries, [&]( const entry & e ) {
        return e.action_id == action_id;
    } );
    if( found == cfg.entries.end() ) {
        return false;
    }
    const auto from = static_cast<int>( found - cfg.entries.begin() );
    const int step = delta < 0 ? -1 : 1;
    for( int i = from + step; i >= 0 && i < static_cast<int>( cfg.entries.size() ); i += step ) {
        if( cfg.entries[i].state == found->state ) {
            std::swap( cfg.entries[from], cfg.entries[i] );
            return true;
        }
    }
    return false;
}

auto state_to_string( slot_state state ) -> std::string
{
    switch( state ) {
        case slot_state::main_bar:
            return "bar";
        case slot_state::more_menu:
            return "more";
        case slot_state::disabled:
            return "off";
    }
    return "more";
}

auto state_from_string( std::string_view s ) -> slot_state
{
    if( s == "bar" ) {
        return slot_state::main_bar;
    }
    if( s == "off" ) {
        return slot_state::disabled;
    }
    return slot_state::more_menu;
}

auto compute_bar_layout( const screen_metrics &screen, const style &st, size_t main_count ) -> bar_layout
{
    const float dp = screen.px_per_dp;
    const float scale = clamp_size( st.size_pct );
    const float margin = 6.0f * dp;
    const float pad = 6.0f * dp;
    const float gap = 4.0f * dp;
    float bw = std::max( min_touch_dp, 56.0f * scale ) * dp;
    const float bh = std::max( min_touch_dp, 60.0f * scale ) * dp;

    const auto fits = [&]( float button_w ) {
        const float avail = screen.width - 2.0f * margin - 2.0f * pad + gap;
        return std::max( 1, static_cast<int>( std::floor( avail / ( button_w + gap ) ) ) );
    };

    size_t slots = main_count + 1;
    auto max_fit = static_cast<size_t>( fits( bw ) );
    if( slots > max_fit ) {
        bw = min_touch_dp * dp; // shrink to the smallest comfortable touch target first
        max_fit = static_cast<size_t>( fits( bw ) );
    }
    bar_layout out;
    out.visible_main = std::min( main_count, max_fit - 1 );
    slots = out.visible_main + 1;

    const float width = 2.0f * pad + static_cast<float>( slots ) * bw +
                        static_cast<float>( slots - 1 ) * gap;
    const float height = bh + 2.0f * pad;
    float x = ( screen.width - width ) * 0.5f;
    if( st.horizontal == align::left ) {
        x = margin;
    } else if( st.horizontal == align::right ) {
        x = screen.width - margin - width;
    }
    x = std::max( 0.0f, x );
    const float y = std::max( 0.0f, screen.height - screen.bottom_reserved - st.offset_px - height );
    out.bar = { x, y, width, height };

    float cx = x + pad;
    for( size_t i = 0; i < out.visible_main; i++ ) {
        out.buttons.push_back( { cx, y + pad, bw, bh } );
        cx += bw + gap;
    }
    out.more_button = { cx, y + pad, bw, bh };
    return out;
}

auto compute_menu_layout( const screen_metrics &screen, const style &st, const bar_layout &bar,
                          size_t tile_count, bool edit_mode ) -> menu_layout
{
    const float dp = screen.px_per_dp;
    const float scale = clamp_size( st.size_pct );
    const float margin = 8.0f * dp;
    const float gap = 6.0f * dp;
    const float header_h = std::max( min_touch_dp, 48.0f * scale ) * dp;
    const float tool_h = edit_mode ? min_touch_dp * dp : 0.0f;
    const float tile_h = std::max( min_touch_dp, 56.0f * scale ) * dp;

    menu_layout out;
    const float panel_w = std::min( screen.width - 2.0f * margin, 440.0f * dp );
    const auto rows = static_cast<float>( ( tile_count + 1 ) / 2 );
    out.content_height = rows * ( tile_h + gap ) + gap;

    const float wanted_h = header_h + tool_h + out.content_height;
    const float min_h = header_h + tool_h + tile_h + 2.0f * gap;
    const float room = bar.bar.y - 2.0f * margin;
    const float panel_h = std::min( wanted_h, std::max( room, min_h ) );

    float px = ( screen.width - panel_w ) * 0.5f;
    if( st.horizontal == align::left ) {
        px = margin;
    } else if( st.horizontal == align::right ) {
        px = screen.width - margin - panel_w;
    }
    const float py = std::max( margin, bar.bar.y - margin - panel_h );
    out.panel = { px, py, panel_w, panel_h };

    const float btn = header_h - 8.0f * dp;
    out.close_button = { px + panel_w - btn - 4.0f * dp, py + 4.0f * dp, btn, btn };
    out.gear_button = { out.close_button.x - btn - 4.0f * dp, py + 4.0f * dp, btn, btn };

    if( edit_mode ) {
        out.toolbar = { px, py + header_h, panel_w, tool_h };
        const float tw = ( panel_w - 2.0f * gap ) / static_cast<float>( edit_tool_count );
        for( int i = 0; i < edit_tool_count; i++ ) {
            out.tool_buttons.push_back( { px + gap + static_cast<float>( i ) * tw, out.toolbar.y,
                                          tw - 2.0f * dp, tool_h } );
        }
    }

    out.viewport = { px, py + header_h + tool_h, panel_w, panel_h - header_h - tool_h };
    const float tile_w = ( panel_w - 3.0f * gap ) * 0.5f;
    for( size_t i = 0; i < tile_count; i++ ) {
        const auto col = static_cast<float>( i % 2 );
        const auto row = static_cast<float>( i / 2 );
        out.tiles.push_back( { gap + col * ( tile_w + gap ), gap + row * ( tile_h + gap ), tile_w, tile_h } );
    }
    out.max_scroll = std::max( 0.0f, out.content_height - out.viewport.h );
    return out;
}

auto clamp_scroll( const menu_layout &menu, float scroll ) -> float
{
    return std::clamp( scroll, 0.0f, menu.max_scroll );
}

auto hit_test_menu( const menu_layout &menu, float scroll, float x, float y ) -> menu_hit
{
    if( !menu.panel.contains( x, y ) ) {
        return { .kind = hit_kind::outside };
    }
    if( menu.close_button.contains( x, y ) ) {
        return { .kind = hit_kind::close };
    }
    if( menu.gear_button.contains( x, y ) ) {
        return { .kind = hit_kind::gear };
    }
    for( size_t i = 0; i < menu.tool_buttons.size(); i++ ) {
        if( menu.tool_buttons[i].contains( x, y ) ) {
            return { .kind = hit_kind::tool, .index = static_cast<int>( i ) };
        }
    }
    if( menu.viewport.contains( x, y ) ) {
        const float lx = x - menu.viewport.x;
        const float ly = y - menu.viewport.y + clamp_scroll( menu, scroll );
        for( size_t i = 0; i < menu.tiles.size(); i++ ) {
            if( menu.tiles[i].contains( lx, ly ) ) {
                return { .kind = hit_kind::tile, .index = static_cast<int>( i ) };
            }
        }
    }
    return { .kind = hit_kind::none };
}

auto hit_test_bar( const bar_layout &bar, float x, float y ) -> int
{
    if( bar.more_button.contains( x, y ) ) {
        return more_button_hit;
    }
    for( size_t i = 0; i < bar.buttons.size(); i++ ) {
        if( bar.buttons[i].contains( x, y ) ) {
            return static_cast<int>( i );
        }
    }
    return -1;
}

} // namespace action_bar
