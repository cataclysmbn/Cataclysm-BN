#include "catalua_bindings.h"
#include "catalua_bindings_utils.h"
#include "catalua_luna.h"
#include "catalua_luna_doc.h"
#include "construction.h"
#include "craft/construction_category.h"
#include "craft/construction_group.h"
#include "map/mapdata.h"
#include "requirements.h"
#include "skill.h"

#include <map>
#include <set>
#include <string>

auto cata::detail::reg_construction(sol::state& lua) -> void {
#define UT_CLASS construction
    {
        DOC("A construction as defined in JSON. Read-only. Get one by calling `obj()` on its id.");
        auto ut = luna::new_usertype<UT_CLASS>(lua, luna::no_bases, luna::no_constructor);

        SET_MEMB_RO(id);
        DOC("Construction menu tab this construction is listed in.");
        SET_MEMB_RO(category);
        DOC("Menu entry of this construction. Several constructions can share one group.");
        SET_MEMB_RO(group);
        DOC("Translated note shown with the requirements. Empty if there is none.");
        luna::set_prop(ut, "pre_note", [](const UT_CLASS& c) -> std::string {
            return c.pre_note.translated();
        });

        DOC("Terrain needed to start. The id is empty (`is_valid()` is false) if not used.");
        SET_MEMB_RO(pre_terrain);
        DOC("Furniture needed to start. The id is empty (`is_valid()` is false) if not used.");
        SET_MEMB_RO(pre_furniture);
        DOC("Terrain placed on completion. The id is empty (`is_valid()` is false) if not used.");
        SET_MEMB_RO(post_terrain);
        DOC("Furniture placed on completion. The id is empty (`is_valid()` is false) if not used.");
        SET_MEMB_RO(post_furniture);
        DOC("Id of the item group spawned on completion. Empty if there is none.");
        luna::set_prop(ut, "byproduct_item_group", [](const UT_CLASS& c) -> std::string {
            return c.byproduct_item_group.str();
        });

        // Containers are returned by value: sol2 would otherwise let Lua edit the loaded data.
        DOC("Flags the target tile must have. Returns a copy.");
        luna::set_prop(ut, "pre_flags", [](const UT_CLASS& c) -> std::set<std::string> {
            return c.pre_flags;
        });
        DOC("Flags the target tile must not have. Returns a copy.");
        luna::set_prop(ut, "deny_flags", [](const UT_CLASS& c) -> std::set<std::string> {
            return c.deny_flags;
        });
        DOC("Flags that change what happens on completion, e.g. `keep_items`. Returns a copy.");
        luna::set_prop(ut, "post_flags", [](const UT_CLASS& c) -> std::set<std::string> {
            return c.post_flags;
        });
        DOC("Skill levels needed to build this. Returns a copy.");
        luna::set_prop(ut, "required_skills", [](const UT_CLASS& c) -> std::map<skill_id, int> {
            return c.required_skills;
        });

        DOC("Base build time, before world options, skills and helpers are applied.");
        SET_MEMB_RO(time);
        DOC("Whether the target terrain must be diggable.");
        SET_MEMB_RO(needs_diggable);
        DOC("Whether this starts a new vehicle.");
        SET_MEMB_RO(vehicle_start);
        DOC("Whether this is listed in the construction menu.");
        SET_MEMB_RO(on_display);
        DOC("Whether this can be built in the dark.");
        SET_MEMB_RO(dark_craftable);

        DOC("Tools, qualities and components needed, or nil if they are not defined.");
        luna::set_fx(ut, "get_requirements", [](const UT_CLASS& c) -> const requirement_data* {
            return c.requirements.is_valid() ? &c.requirements.obj() : nullptr;
        });
        DOC("Whether the requirements are blacklisted, which hides this construction.");
        SET_FX(is_blacklisted);
    }
#undef UT_CLASS

#define UT_CLASS construction_group
    {
        DOC("Construction menu entry, shared by all constructions with the same result.");
        auto ut = luna::new_usertype<UT_CLASS>(lua, luna::no_bases, luna::no_constructor);

        SET_MEMB_RO(id);
        DOC("Translated name.");
        SET_FX(name);
    }
#undef UT_CLASS

#define UT_CLASS construction_category
    {
        DOC("Construction menu tab.");
        auto ut = luna::new_usertype<UT_CLASS>(lua, luna::no_bases, luna::no_constructor);

        SET_MEMB_RO(id);
        DOC("Translated name.");
        SET_FX(name);
    }
#undef UT_CLASS
}
