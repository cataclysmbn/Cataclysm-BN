#include "magic/magic_teleporter_list.h"

#include "character/avatar.h"
#include "character/character.h"
#include "game/bodypart.h"
#include "game/calendar.h"
#include "game/game.h"
#include "game/messages.h"
#include "map/map.h"
#include "map/map_iterator.h"
#include "math/coordinates.h"
#include "math/line.h"
#include "platform/cursesdef.h"
#include "ui/color.h"
#include "ui/output.h"
#include "ui/panels.h"
#include "ui/string_input_popup.h"
#include "ui/ui.h"
#include "utils/catacharset.h"
#include "utils/enums.h"
#include "utils/json.h"
#include "utils/string_formatter.h"
#include "utils/translations.h"
#include "utils/type_id.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <memory>
#include <utility>

static auto popup_string(std::string& result, std::string& title) -> bool {
    string_input_popup popup;
    popup.title(title);
    popup.text("").only_digits(false);
    popup.query();
    if (popup.canceled()) { return false; }
    result = popup.text();
    return true;
}

auto teleporter_list::activate_teleporter(const translocator_location& loc) -> bool {
    std::string point_name;
    std::string title = _("Name this gate.");
    popup_string(point_name, title);
    return known_teleporters.emplace(loc, point_name).second;
}

void teleporter_list::deactivate_teleporter(const translocator_location& loc) {
    known_teleporters.erase(loc);
}

// returns the first valid teleport location near a teleporter
static auto find_valid_teleporters_omt(const tripoint_abs_omt& omt_pt)
    -> std::optional<tripoint_omt_ms> {
    // this is the top left hand square of the global absolute coordinate
    // of the overmap terrain we want to try to teleport to.
    // an OMT is SEEX * SEEY in size
    mapbuffer& buf = get_map().get_mapbuffer();
    auto omt_view = buf.get_abs_omt_view(omt_pt, {.mode = mapbuffer_lookup_mode::load_from_disk});

    if (!omt_view || !omt_view->has_any_submap()) { return std::nullopt; }

    for (point_omt_sm submap_tile : point_range(point_omt_sm(0, 0), point_omt_sm(1, 1))) {
        auto submap_view = omt_view->get_submap_view(submap_tile);
        if (!submap_view) { return std::nullopt; }
        for (point_sm_ms submap_map_square : submap_view->tiles()) {
            auto furn = submap_view->tile(submap_map_square).get_furn();
            if (furn.is_valid()) {
                if (furn->has_flag("TRANSLOCATOR")) {
                    return tripoint_omt_ms(
                        project_combine(submap_tile, submap_map_square), omt_pt.z());
                }
            }
        }
    }
    return std::nullopt;
}

auto teleporter_list::place_avatar_overmap(Character& you, const tripoint_abs_omt& omt_pt) const
    -> bool {
    std::optional<tripoint_omt_ms> omt_dest = find_valid_teleporters_omt(omt_pt);
    if (!omt_dest) { return false; }
    // WARN: Legacy hack here
    // Dont know how to do it any better though
    const auto local_dest = tripoint_bub_ms(
        omt_dest->x() + g_half_mapsize_x, omt_dest->y() + g_half_mapsize_y, omt_dest->z());
    you.add_effect(efftype_id("ignore_fall_damage"), 1_seconds, bodypart_str_id::NULL_ID(), 0, true);
    g->place_player_overmap(omt_pt);
    g->place_player(local_dest);
    return true;
}

void teleporter_list::translocate(const std::set<tripoint_bub_ms>& targets) {
    const auto& dim = get_avatar().get_dimension();
    if (std::ranges::none_of(known_teleporters, [&](const auto& gate) {
            return gate.first.dim == dim;
        })) {
        // we can't go somewhere if we don't know how to get there!
        add_msg(m_bad, _("No translocator target known."));
        return;
    }
    std::optional<tripoint_abs_omt> omt_dest = choose_teleport_location();
    if (!omt_dest) {
        add_msg(_("Teleport canceled."));
        return;
    }

    bool valid_targets = false;
    for (const tripoint_bub_ms& pt : targets) {
        Character* you = g->critter_at<Character>(pt);

        if (you && you->is_avatar()) {
            valid_targets = true;
            if (!place_avatar_overmap(*you, *omt_dest)) {
                add_msg(_("Failed to teleport.  Teleporter obstructed or destroyed."));
                deactivate_teleporter({.dim = dim, .pos = *omt_dest});
            }
        }
    }

    if (!valid_targets) { add_msg(_("No valid targets to teleport.")); }
}

auto teleporter_list::knows_translocator(const translocator_location& loc) const -> bool {
    return known_teleporters.contains(loc);
}

void teleporter_list::serialize(JsonOut& json) const {
    json.start_object();

    json.member("known_teleporters");
    json.start_array();
    for (const auto& [loc, name] : known_teleporters) {
        json.start_object();
        json.member("dimension", loc.dim);
        json.member("position", loc.pos);
        json.member("name", name);
        json.end_object();
    }
    json.end_array();

    json.end_object();
}

void teleporter_list::deserialize(JsonIn& jsin) {
    JsonObject data = jsin.get_object();

    for (JsonObject jo : data.get_array("known_teleporters")) {
        tripoint_abs_omt temp_pos;
        jo.read("position", temp_pos);
        std::string name;
        jo.read("name", name);
        // Saves made before gates stored their dimension only had overworld gates.
        dimension_id dim;
        jo.read("dimension", dim);

        known_teleporters.emplace(translocator_location{.dim = dim, .pos = temp_pos}, name);
    }
}

class teleporter_callback: public uilist_callback {
private:
    // to make it easier to get the callback from the known_teleporters
    std::map<int, tripoint_abs_omt> index_pairs;

public:
    teleporter_callback(std::map<int, tripoint_abs_omt>& ip): index_pairs(ip) {}
    void refresh(uilist* menu) override {
        const int entnum = menu->selected;
        const int start_x = menu->w_width - menu->pad_right;
        mvwputch(menu->window, point(start_x, 0), c_magenta, LINE_OXXX);
        mvwputch(menu->window, point(start_x, menu->w_height - 1), c_magenta, LINE_XXOX);
        for (int i = 1; i < menu->w_height - 1; i++) {
            mvwputch(menu->window, point(start_x, i), c_magenta, LINE_XOXO);
        }
        if (entnum >= 0 && static_cast<size_t>(entnum) < index_pairs.size()) {
            avatar& player_character = get_avatar();
            overmap_ui::draw_overmap_chunk(
                menu->window, player_character, index_pairs[entnum], point(start_x + 1, 1), 29, 21);
            int dist = rl_dist(player_character.abs_omt_pos(), index_pairs[entnum]);
            mvwprintz(menu->window, point(start_x + 2, 1), c_white,
                      string_format(_("Distance: %d %s"), dist, index_pairs[entnum].to_string()));
        }
        wnoutrefresh(menu->window);
    }
};

auto teleporter_list::choose_teleport_location() -> std::optional<tripoint_abs_omt> {
    std::optional<tripoint_abs_omt> ret = std::nullopt;

    uilist teleport_selector;
    teleport_selector.w_height_setup = 24;

    int index = 0;
    int column_width = 25;
    std::map<int, tripoint_abs_omt> index_pairs;
    const auto& dim = get_avatar().get_dimension();
    for (const auto& [loc, name] : known_teleporters) {
        if (loc.dim != dim) { continue; }
        teleport_selector.addentry(index, true, 0, name);
        column_width = std::max(column_width, utf8_width(name));
        index_pairs.emplace(index, loc.pos);
        index++;
    }
    teleporter_callback cb(index_pairs);
    teleport_selector.callback = &cb;
    teleport_selector.w_width_setup = 38 + column_width;
    teleport_selector.pad_right_setup = 33;
    teleport_selector.title = _("Choose Translocator Gate");

    teleport_selector.query();

    if (teleport_selector.ret >= 0) { ret = index_pairs[teleport_selector.ret]; }
    return ret;
}
