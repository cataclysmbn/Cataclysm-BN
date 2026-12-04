#pragma once

/// Platform-independent model of the Android bottom HUD action bar: which actions exist, which
/// ones the player pinned/hid/reordered, and where every button goes on screen.
/// Contains no SDL, no game state and no I/O so that it can be unit tested on any platform.
/// Rendering and touch handling live in sdltiles.cpp, persistence in action_bar_io.cpp.

#include <string>
#include <string_view>
#include <vector>

namespace action_bar
{

/// Index of an icon in the 5x4 icon atlas ( android/actionbar_icons.png ). -1 means "no icon".
namespace icon
{
constexpr int none = -1;
constexpr int inventory = 0;
constexpr int examine = 1;
constexpr int craft = 2;
constexpr int map = 3;
constexpr int attack = 4;
constexpr int wield = 5;
constexpr int pickup = 6;
constexpr int wait = 7;
constexpr int vehicle = 8;
constexpr int character = 9;
constexpr int look = 10;
constexpr int fire = 11;
constexpr int drop = 12;
constexpr int sleep = 13;
constexpr int save = 14;
constexpr int more = 15;
constexpr int gear = 16;
constexpr int close = 17;
constexpr int left = 18;
constexpr int right = 19;
constexpr int atlas_cols = 5;
constexpr int atlas_rows = 4;
} // namespace icon

enum class slot_state {
    main_bar, ///< always visible on the bar
    more_menu, ///< inside the expandable MORE menu
    disabled ///< hidden everywhere
};

/// An action the bar knows about. action_id is an existing keybinding action id (keybindings.json).
struct action_def {
    std::string action_id;
    std::string label;
    int icon = icon::none;
};

struct entry {
    std::string action_id;
    slot_state state = slot_state::more_menu;
};

/// Order of `entries` is the display order inside each state.
struct config {
    std::vector<entry> entries;
};

struct rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    auto contains( float px, float py ) const -> bool {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

enum class align { left, center, right };

struct style {
    int size_pct = 100; ///< button size, percent of the default (clamped to 60..160)
    align horizontal = align::center;
    float offset_px = 0.0f; ///< lift the bar this many pixels above its default position
};

struct screen_metrics {
    float width = 0.0f;
    float height = 0.0f;
    float px_per_dp = 1.0f;
    float bottom_reserved = 0.0f; ///< pixels at the bottom already used by other controls
};

// ---- catalogue & configuration ----------------------------------------------------------------

/// Every action that can be placed on the bar, in default order.
auto catalogue() -> const std::vector<action_def> &; // *NOPAD*
auto find_def( std::string_view action_id ) -> const action_def *; // *NOPAD*

/// Default layout: the 8 mockup actions pinned, the rest of the 15 essentials first in MORE.
auto default_config() -> config;

/// Removes unknown/duplicate actions and appends missing catalogue actions to MORE.
auto normalize( config &cfg ) -> void;

auto ids_in_state( const config &cfg, slot_state state ) -> std::vector<std::string>;
auto state_of( const config &cfg, std::string_view action_id ) -> slot_state;
auto set_state( config &cfg, std::string_view action_id, slot_state state ) -> bool;

/// Moves an action one step earlier (delta < 0) or later (delta > 0) among actions sharing its state.
auto move_entry( config &cfg, std::string_view action_id, int delta ) -> bool;

auto state_to_string( slot_state state ) -> std::string;
auto state_from_string( std::string_view s ) -> slot_state;

// ---- layout -----------------------------------------------------------------------------------

constexpr float min_touch_dp = 44.0f;

struct bar_layout {
    rect bar;
    std::vector<rect> buttons; ///< one per visible pinned action
    rect more_button;
    size_t visible_main = 0; ///< pinned actions that fit; the rest overflow into the MORE menu
};

/// Lays the bar out for `main_count` pinned actions plus the MORE button.
auto compute_bar_layout( const screen_metrics &screen, const style &st, size_t main_count ) -> bar_layout;

struct menu_layout {
    rect panel;
    rect close_button;
    rect gear_button;
    rect toolbar; ///< edit mode only, otherwise zero sized
    std::vector<rect> tool_buttons; ///< edit mode only
    rect viewport; ///< scrollable area
    std::vector<rect> tiles; ///< relative to the top-left of the viewport, before scrolling
    float content_height = 0.0f;
    float max_scroll = 0.0f;
};

constexpr int edit_tool_count = 6; ///< to bar, to menu, off, earlier, later, reset

auto compute_menu_layout( const screen_metrics &screen, const style &st, const bar_layout &bar,
                          size_t tile_count, bool edit_mode ) -> menu_layout;

auto clamp_scroll( const menu_layout &menu, float scroll ) -> float;

enum class hit_kind { none, outside, close, gear, tool, tile };

struct menu_hit {
    hit_kind kind = hit_kind::none;
    int index = -1;
    auto operator==( const menu_hit & ) const -> bool = default; // *NOPAD*
};

auto hit_test_menu( const menu_layout &menu, float scroll, float x, float y ) -> menu_hit;

/// Which bar button (0..visible_main-1) or the MORE button (-2) is at this point, -1 for none.
auto hit_test_bar( const bar_layout &bar, float x, float y ) -> int;
constexpr int more_button_hit = -2;

} // namespace action_bar
