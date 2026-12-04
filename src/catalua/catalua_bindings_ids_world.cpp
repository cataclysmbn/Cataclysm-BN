#include "catalua/catalua_bindings_ids_common.h"
#include "character/mutation.h"
#include "character/skill.h"
#include "craft/recipe.h"
#include "item/ammo_effect.h"
#include "magic/magic.h"
#include "map/mapdata.h"
#include "map/trap.h"
#include "monster/monstergenerator.h"
#include "overmap/omdata.h"

auto cata::detail::reg_game_ids_world(sol::state& lua) -> void {
    reg_id<mutation_branch, false>(lua);
    reg_id<mutation_category_trait, false>(lua);
    reg_id<oter_t, true>(lua);
    reg_id<recipe, false>(lua);
    reg_id<Skill, false>(lua);
    reg_id<species_type, false>(lua);
    reg_id<spell_type, false>(lua);
    reg_id<ter_t, true>(lua);
    reg_id<trap, true>(lua);
    reg_id<ammo_effect, true>(lua);
}
