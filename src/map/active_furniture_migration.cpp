#include "active_furniture_migration.h"

#include "../active_tile_data.h"
#include "mapdata.h"
#include "submap.h"

auto migrate_active_furniture_types(submap& sm) -> void {
    for (auto& [pos, atd] : sm.active_furniture) {
        const auto& def = sm.get_furn(pos).obj().active;
        if (!def || !atd || atd->get_type() == def->get_type()) { continue; }
        const auto last_updated = atd->get_last_updated();
        atd.reset(def->clone());
        atd->set_last_updated(last_updated);
    }
}
