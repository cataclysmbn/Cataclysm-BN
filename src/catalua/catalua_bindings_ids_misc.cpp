#include "catalua/catalua_bindings_ids_common.h"
#include "character/martialarts.h"
#include "character/scenario.h"
#include "craft/requirements.h"
#include "enchantments/enchantment_flag.h"
#include "enchantments/enchantment_value.h"
#include "game/mod_manager.h"
#include "game/perk.h"
#include "item/fault.h"
#include "item/vitamin.h"
#include "map/emit.h"
#include "monster/mongroup.h"
#include "utils/type_id.h"

auto cata::detail::reg_game_ids_misc(sol::state& lua) -> void {
    reg_id<MOD_INFORMATION, false>(lua);
    reg_id<MonsterGroup, false>(lua);
    reg_id<scenario, false>(lua);
    reg_id<weapon_category, false>(lua);
    reg_id<emit, false>(lua);
    reg_id<fault, false>(lua);
    reg_id<quality, false>(lua);
    reg_id<vitamin, false>(lua);
    reg_id<enchantment, false>(lua);
    reg_id<enchantment_value, false>(lua);
    reg_id<enchantment_flag, false>(lua);
    reg_id<perk, false>(lua);
}
