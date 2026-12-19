#include "item/ammo_effect.h"
#include "catalua_bindings_ids_common.h"
#include "magic/magic.h"
#include "map/mapdata.h"
#include "map/trigger_zones.h"
#include "monstergenerator.h"
#include "mutation.h"
#include "overmap/omdata.h"
#include "recipe.h"
#include "skill.h"
#include "trap.h"
#include "weather/weather_type.h"

auto cata::detail::reg_game_ids_world( sol::state &lua ) -> void
{
    reg_id<mutation_branch, false>( lua );
    reg_id<mutation_category_trait, false>( lua );
    reg_id<oter_t, true>( lua );
    reg_id<recipe, false>( lua );
    reg_id<Skill, false>( lua );
    reg_id<species_type, false>( lua );
    reg_id<spell_type, false>( lua );
    reg_id<ter_t, true>( lua );
    reg_id<trap, true>( lua );
    reg_id<trigger_zone_type, true>( lua );
    reg_id<weather_type, true>( lua );
    reg_id<ammo_effect, true>( lua );
}
