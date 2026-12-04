#include "../src/overmap/overmapbuffer.h"
#include "activity/player_activity.h"
#include "catch/catch.hpp"
#include "character/avatar.h"
#include "game/game.h"
#include "item/item.h"
#include "item/itype.h"
#include "map/map.h"
#include "map_helpers.h"
#include "math/coordinates.h"
#include "npc/npc.h"
#include "overmap/overmapbuffer_registry.h"
#include "player_helpers.h"
#include "state_helpers.h"
#include "utils/debug.h"
#include "utils/safe_reference.h"
#include "utils/type_id.h"

#include <memory>
#include <string>
#include <utility>

static const activity_id ACT_READ("ACT_READ");


TEST_CASE("npc_book_activity_safe_reference_cleanup", "[npc][safe_reference]") {
    clear_all_state();
    const auto cleanup = on_out_of_scope([] { clear_all_state(); });

    // Spawn an NPC and give it a book to read.
    npc& reader = spawn_npc(tripoint_bub_ms(60, 60, 0), "test_talker");
    detached_ptr<item> det = item::spawn("novel_western");
    item& book = *det;
    reader.i_add(std::move(det));
    REQUIRE(book.type->book);

    // Assign an ACT_READ activity with the book as target.
    auto act = std::make_unique<player_activity>(ACT_READ, 100, 0, reader.getID().get_value());
    act->targets.emplace_back(book);
    reader.assign_activity(std::move(act));

    REQUIRE(reader.activity->id() == ACT_READ);
    REQUIRE(!reader.activity->targets.empty());
    REQUIRE(reader.activity->targets.front().is_accessible());

    // Remove only this NPC from its overmapbuffer, so that only active_npc holds the NPC. Do not
    // clear the buffers: after a clear, later tests can get new overmap terrain with map extra
    // vehicles, such as roadblock police cars, next to the bubble.
    get_overmapbuffer(reader.get_dimension()).remove_npc(reader.getID());

    // Unload NPCs — reload_npcs() calls unload_npcs() (clearing active_npc,
    // which destroys the NPC and releases its safe_reference) then load_npcs()
    g->reload_npcs();

    const auto debug_msg = capture_debugmsg_during([]() { cleanup_references(); });

    CHECK(debug_msg.find("mem_count") == std::string::npos);
}
