#include "catalua/catalua_bindings.h"
#include "catalua/catalua_bindings_utils.h"
#include "catalua/catalua_coord.h"
#include "catalua/catalua_luna.h"
#include "catalua/catalua_luna_doc.h"
#include "game/perk.h"
#include "ui/popup.h"
#include "ui/string_input_popup.h"
#include "ui/ui.h"

void cata::detail::reg_perk(sol::state& lua) {
#define UT_CLASS perk
    sol::usertype<perk> ut = luna::new_usertype<perk>(lua, luna::no_bases, luna::no_constructor);
    SET_MEMB(id);
    SET_FX(get_name);
    SET_FX(get_description);
    SET_FX(get_category);
}
