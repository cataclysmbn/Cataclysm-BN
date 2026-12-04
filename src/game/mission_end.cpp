#include "character/avatar.h"
#include "game/game.h"
#include "game/messages.h"
#include "game/mission.h" // IWYU pragma: associated
#include "item/item.h"
#include "math/rng.h"
#include "npc/npc.h"
#include "utils/debug.h"
#include "utils/translations.h"

#include <memory>

void mission_end::deposit_box(mission* miss) {
    npc* p = g->find_npc(miss->get_npc_id());
    if (p == nullptr) {
        debugmsg("could not find mission NPC %d", miss->get_npc_id().get_value());
        return;
    }
    // Npc leaves your party
    p->set_attitude(NPCATT_NULL);
    std::string itemName = "deagle_44";
    if (one_in(4)) {
        itemName = "katana";
    } else if (one_in(3)) {
        itemName = "m4a1";
    }
    g->u.i_add(item::spawn(itemName, calendar::start_of_cataclysm));
    add_msg(m_good, _("%s gave you an item from the deposit box."), p->name);
}
