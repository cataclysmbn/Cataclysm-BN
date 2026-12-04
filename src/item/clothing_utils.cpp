#include "item/clothing_utils.h"

#include "character/character.h"
#include "item/item.h"
#include "utils/flag.h"

auto is_compact(const item& it, const Character& c) -> bool {
    return it.has_flag(flag_COMPACT) || (it.has_flag(flag_FIT) && it.get_avg_encumber(c) <= 10);
}
