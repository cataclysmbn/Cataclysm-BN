#include "item/locations.h"

#include "character/character.h"
#include "character/player.h"
#include "game/game.h"
#include "game/location_ptr.h"
#include "item/item.h"
#include "item/itype.h"
#include "item/iuse_actor.h"
#include "map/map.h"
#include "map/mapbuffer.h"
#include "map/submap.h"
#include "monster/monster.h"
#include "npc/npc.h"
#include "rot/rot.h"
#include "utils/debug.h"
#include "utils/detached_ptr.h"
#include "vehicle/veh_type.h"
#include "vehicle/vehicle.h"
#include "vehicle/vehicle_part.h"
#include "vehicle/vpart_position.h"
#include "vehicle/vpart_range.h"
#include "weather/weather.h"

namespace {

auto resident_tile_lookup() -> mapbuffer_lookup_options {
    return {
        .mode = mapbuffer_lookup_mode::resident_only,
    };
}

auto cost_split_helper(const item* it, int qty) -> const item* {
    if (!it->count_by_charges() || qty <= 0 || qty >= it->charges) { return it; }
    item* split = item::spawn_temporary(*it);
    split->charges = qty;
    return split;
}

} // namespace


auto fake_item_location::detach(item*) -> detached_ptr<item> {
    debugmsg("Attempted to detach a fake item");
    return detached_ptr<item>();
}

void fake_item_location::attach(detached_ptr<item>&&) {
    debugmsg("Attempted to attach to a fake location");
}

auto fake_item_location::is_loaded(const item*) const -> bool {
    return false; // Loaded means in the reality bubble so no
}

auto fake_item_location::bub_pos(const item*) const -> tripoint_bub_ms {
    debugmsg("Attempted to find the position of a fake item");
    return tripoint_bub_ms::zero();
}

auto fake_item_location::abs_pos(const item*) const -> tripoint_abs_ms {
    debugmsg("Attempted to find the position of a fake item");
    return tripoint_abs_ms::zero();
}

auto fake_item_location::get_dimension(const item*) const -> dimension_id {
    debugmsg("Attempted to find the dimension of a fake item");
    return dimension_id{};
}

auto fake_item_location::where() const -> item_location_type {
    debugmsg("Attempted to get the where of a fake item");
    return item_location_type::invalid;
}

auto fake_item_location::obtain_cost(const Character&, int, const item*) const -> int {
    debugmsg("Attempted to get the obtain cost of a fake item");
    return 0;
}

auto fake_item_location::describe(const Character*, const item*) const -> std::string {
    return "Error: Nowhere";
}

auto temp_item_location::describe(const Character*, const item*) const -> std::string {
    return "You shouldn't see this";
}
auto temp_item_location::detach(item* it) -> detached_ptr<item> {
    debugmsg("Attempted to detach a fake item\nPlease report this as a bug");
    return item::spawn(*it);
}

void temp_item_location::attach(detached_ptr<item>&& it) { g->add_fake_item(std::move(it)); }

auto temp_item_location::is_loaded(const item*) const -> bool { return false; }

auto temp_item_location::bub_pos(const item*) const -> tripoint_bub_ms {
    return tripoint_bub_ms::zero();
}

auto temp_item_location::abs_pos(const item*) const -> tripoint_abs_ms {
    return tripoint_abs_ms::zero();
}

auto temp_item_location::get_dimension(const item*) const -> dimension_id { return dimension_id{}; }

auto temp_item_location::where() const -> item_location_type {
    return item_location_type::character;
}

auto temp_item_location::obtain_cost(const Character&, int, const item*) const -> int {
    return 100;
}

auto character_item_location::detach(item* it) -> detached_ptr<item> {
    return holder->inv_remove_item(it);
}

void character_item_location::attach(detached_ptr<item>&& obj) { holder->i_add(std::move(obj)); }

auto character_item_location::is_loaded(const item*) const -> bool { return holder->is_loaded(); }

auto character_item_location::bub_pos(const item*) const -> tripoint_bub_ms {
    return holder->bub_pos();
}

auto character_item_location::abs_pos(const item*) const -> tripoint_abs_ms {
    return holder->abs_pos();
}

auto character_item_location::get_dimension(const item*) const -> dimension_id {
    return holder->get_dimension();
}

auto character_item_location::where() const -> item_location_type {
    return item_location_type::character;
}

auto character_item_location::obtain_cost(const Character& ch, int qty, const item* it) const
    -> int {
    const item* split_stack = cost_split_helper(it, qty);
    return dynamic_cast<const player*>(&ch)
        ->item_handling_cost(*split_stack, true, INVENTORY_HANDLING_PENALTY);
}

auto character_item_location::describe(const Character* ch, const item* it) const -> std::string {
    if (ch == holder) {
        auto parents = holder->parents(*it);
        if (!parents.empty() && holder->is_worn(*parents.back())) {
            return parents.back()->type_name();

        } else if (holder->is_worn(*it)) {
            return _("worn");

        } else {
            return _("inventory");
        }
    } else {
        return holder->name;
    }
}

npc_mission_item_location::npc_mission_item_location(npc* h): character_item_location(h) {};

auto npc_mission_item_location::detach(item* it) -> detached_ptr<item> {
    auto* as_npc = static_cast<npc*>(holder);
    return as_npc->companion_mission_inv.remove_item(it);
}

void npc_mission_item_location::attach(detached_ptr<item>&& obj) {
    auto* as_npc = static_cast<npc*>(holder);
    as_npc->companion_mission_inv.add_item(std::move(obj), false);
}

auto wield_item_location::detach(item* it) -> detached_ptr<item> {
    for (std::pair<const bodypart_str_id, bodypart>& part : holder->get_body()) {
        if (&*part.second.wielding.wielded == it) {
            detached_ptr<item> d = part.second.wielding.wielded.release();
            return d;
        }
    }
    debugmsg("Could not find wielded item for detach");
    return detached_ptr<item>();
}

void wield_item_location::attach(detached_ptr<item>&& obj) {
    auto& body = holder->get_body();
    auto iter = body.find(body_part_arm_r);
    if (iter != body.end()) {
        bodypart& part = holder->get_part(body_part_arm_r);
        part.wielding.wielded = std::move(obj);
    }
}

auto wield_item_location::obtain_cost(const Character& ch, int qty, const item* it) const -> int {
    const item* split_stack = cost_split_helper(it, qty);
    return dynamic_cast<const player*>(&ch)->item_handling_cost(*split_stack, false, 0);
}

auto wield_item_location::describe(const Character* ch, const item*) const -> std::string {
    if (ch == holder) { return _("wield"); }
    return holder->get_name();
}

auto wield_item_location::is_loaded(const item*) const -> bool { return holder->is_loaded(); }

auto wield_item_location::bub_pos(const item*) const -> tripoint_bub_ms {
    return holder->bub_pos();
}

auto wield_item_location::abs_pos(const item*) const -> tripoint_abs_ms {
    return holder->abs_pos();
}

auto wield_item_location::get_dimension(const item*) const -> dimension_id {
    return holder->get_dimension();
}

auto wield_item_location::where() const -> item_location_type {
    return item_location_type::character;
}

auto worn_item_location::detach(item* it) -> detached_ptr<item> {
    detached_ptr<item> res;
    res = holder->worn.remove(it);
    if (!res) { debugmsg("Failed to find worn item in detach"); }
    return res;
}


void worn_item_location::attach(detached_ptr<item>&& obj) { holder->add_worn(std::move(obj)); }

auto worn_item_location::obtain_cost(const Character& ch, int qty, const item* it) const -> int {
    const item* split_stack = cost_split_helper(it, qty);
    return dynamic_cast<const player*>(&ch)
        ->item_handling_cost(*split_stack, false, INVENTORY_HANDLING_PENALTY / 2);
}

auto worn_item_location::describe(const Character* ch, const item*) const -> std::string {
    if (ch == holder) { return _("worn"); }
    return holder->name;
}

tile_item_location::tile_item_location(
    const tripoint_abs_ms& position, const dimension_id& dim_id) {
    pos_ = position;
    dim_ = dim_id;
}

auto tile_item_location::detach(item* it) -> detached_ptr<item> {
    detached_ptr<item> res =
        MAPBUFFER_REGISTRY.get(dim_).remove_item(pos_, it, resident_tile_lookup());
    if (res) { return res; }
    debugmsg("Could not find item in tile detach");
    return detached_ptr<item>();
}

void tile_item_location::attach(detached_ptr<item>&& obj) {
    MAPBUFFER_REGISTRY.get(dim_).add_item_or_charges(
        pos_, std::move(obj),
        {
            .lookup = resident_tile_lookup(),
        });
}

auto tile_item_location::is_loaded(const item*) const -> bool {
    return MAPBUFFER_REGISTRY.get(dim_).lookup_submap_in_memory(project_to<coords::sm>(pos_));
}

auto tile_item_location::bub_pos(const item*) const -> tripoint_bub_ms { return abs_to_bub(pos_); }

auto tile_item_location::abs_pos(const item*) const -> tripoint_abs_ms { return pos_; }

auto tile_item_location::get_dimension(const item*) const -> dimension_id { return dim_; }

void tile_item_location::set_dimension(const dimension_id& dim) { dim_ = dim; }

auto tile_item_location::where() const -> item_location_type { return item_location_type::map; }

auto tile_item_location::obtain_cost(const Character& ch, int qty, const item* it) const -> int {
    const item* split_stack = cost_split_helper(it, qty);
    int mv = dynamic_cast<const player*>(&ch)->item_handling_cost(
        *split_stack, true, MAP_HANDLING_PENALTY);
    mv += 100 * rl_dist(ch.abs_pos(), pos_);
    return mv;
}

auto tile_item_location::describe(const Character* ch, const item*) const -> std::string {
    map& here = get_map();
    const auto local = abs_to_map_local(here, pos_);
    std::string res = here.name(local);
    if (ch) {
        res += std::string(" ") += direction_suffix(ch->bub_pos().raw(), abs_to_bub(pos_).raw());
    }
    return res;
}

void tile_item_location::move_by(tripoint_rel_ms offset) { pos_ += offset; }

auto monster_item_location::is_loaded(const item*) const -> bool { return on->is_loaded(); }

auto monster_item_location::bub_pos(const item*) const -> tripoint_bub_ms { return on->bub_pos(); }

auto monster_item_location::abs_pos(const item*) const -> tripoint_abs_ms { return on->abs_pos(); }

auto monster_item_location::get_dimension(const item*) const -> dimension_id {
    return on->get_dimension();
}

auto monster_item_location::where() const -> item_location_type {
    return item_location_type::monster;
}

auto monster_item_location::obtain_cost(const Character&, int, const item*) const -> int {
    debugmsg("Tried to find the obtain cost of an item on a monster");
    return 0;
}

auto monster_item_location::describe(const Character*, const item*) const -> std::string {
    return "on monster";
}

auto monster_item_location::detach(item* it) -> detached_ptr<item> { return on->remove_item(it); }

void monster_item_location::attach(detached_ptr<item>&& obj) { on->add_item(std::move(obj)); }

auto monster_component_item_location::detach(item* it) -> detached_ptr<item> {
    return on->remove_corpse_component(*it);
}

void monster_component_item_location::attach(detached_ptr<item>&& obj) {
    on->add_corpse_component(std::move(obj));
}

auto monster_tied_item_location::detach(item*) -> detached_ptr<item> {
    return on->remove_tied_item();
}

void monster_tied_item_location::attach(detached_ptr<item>&& obj) {
    on->set_tied_item(std::move(obj));
}

auto monster_tack_item_location::detach(item*) -> detached_ptr<item> {
    return on->remove_tack_item();
}

void monster_tack_item_location::attach(detached_ptr<item>&& obj) {
    on->set_tack_item(std::move(obj));
}

auto monster_armor_item_location::detach(item*) -> detached_ptr<item> {
    return on->remove_armor_item();
}

void monster_armor_item_location::attach(detached_ptr<item>&& obj) {
    on->set_armor_item(std::move(obj));
}

auto monster_storage_item_location::detach(item*) -> detached_ptr<item> {
    return on->remove_storage_item();
}

void monster_storage_item_location::attach(detached_ptr<item>&& obj) {
    on->set_storage_item(std::move(obj));
}

auto monster_battery_item_location::detach(item*) -> detached_ptr<item> {
    return on->remove_battery_item();
}

void monster_battery_item_location::attach(detached_ptr<item>&& obj) {
    on->set_battery_item(std::move(obj));
}

auto vehicle_item_location::is_loaded(const item*) const -> bool {
    if (!veh || !veh->is_loaded()) { return false; }
    const vehicle_part* const part = veh->find_part_hack(hack_id);
    if (!part) { return false; }

    // Have to check the bounds, the vehicle might be half outside the bubble
    return get_map().inbounds(veh->mount_to_bubble(part->mount));
}

auto vehicle_item_location::bub_pos(const item*) const -> tripoint_bub_ms {
    if (const vehicle_part* const part = veh->find_part_hack(hack_id)) {
        return veh->mount_to_bubble(part->mount);
    }
    return veh->bub_ms_location();
}

auto vehicle_item_location::abs_pos(const item*) const -> tripoint_abs_ms {
    if (const vehicle_part* const part = veh->find_part_hack(hack_id)) {
        return veh->mount_to_abs(part->mount);
    }
    return veh->abs_ms_location();
}

auto vehicle_item_location::get_dimension(const item*) const -> dimension_id {
    return veh->get_dimension();
}

auto vehicle_item_location::where() const -> item_location_type {
    return item_location_type::vehicle;
}

auto vehicle_item_location::detach(item* it) -> detached_ptr<item> {
    const int part_index = veh->get_part_id_hack(hack_id);
    if (part_index < 0) {
        debugmsg("vehicle_item_location::detach: no part for hack_id %d", hack_id);
        return detached_ptr<item>();
    }
    const auto item_pos = veh->mount_to_bubble(veh->part(part_index).mount);
    const auto temperature = rot::temp::for_part(*veh, part_index);
    detached_ptr<item> ret = veh->remove_item(part_index, it);
    if (ret) { ret = item::actualize_rot(std::move(ret), item_pos, temperature, get_weather()); }
    veh->invalidate_mass();
    return ret;
}

void vehicle_item_location::attach(detached_ptr<item>&& obj) {
    const int part_index = veh->get_part_id_hack(hack_id);
    if (part_index >= 0) {
        obj = veh->add_item(part_index, std::move(obj));
        return;
    }
    debugmsg("vehicle_item_location::attach: no part for hack_id %d", hack_id);
}

auto vehicle_item_location::storage_temperature() const -> temperature_flag {
    const int part_index = veh->get_part_id_hack(hack_id);
    return part_index >= 0 ? rot::temp::for_part(*veh, part_index) : temperature_flag::TEMP_NORMAL;
}

auto vehicle_item_location::obtain_cost(const Character& ch, int qty, const item* it) const -> int {
    const item* obj = cost_split_helper(it, qty);
    int mv =
        dynamic_cast<const player*>(&ch)->item_handling_cost(*obj, true, VEHICLE_HANDLING_PENALTY);
    const vehicle_part* const part = veh->find_part_hack(hack_id);
    const tripoint_bub_ms part_pos =
        part ? veh->mount_to_bubble(part->mount) : veh->bub_ms_location();
    mv += 100 * rl_dist(ch.bub_pos(), part_pos);
    return mv;
}

auto vehicle_item_location::describe(const Character* ch, const item*) const -> std::string {
    const int part_index = veh->get_part_id_hack(hack_id);
    if (part_index < 0) { return "Error: missing vehicle part"; }
    vpart_position part_pos(*veh, part_index);
    std::string res;
    if (auto label = part_pos.get_label()) { res = colorize(*label, c_light_blue) + " "; }
    if (auto cargo_part = part_pos.part_with_feature("CARGO", true)) {
        res += cargo_part->part().name();
    } else {
        return "Error: vehicle part without storage";
    }
    if (ch) { res += " " + direction_suffix(ch->bub_pos().raw(), part_pos.pos().raw()); }
    return res;
}

auto vehicle_base_item_location::detach(item*) -> detached_ptr<item> {
    debugmsg("Attempted to detach a vehicle base part");
    return detached_ptr<item>();
}

void vehicle_base_item_location::attach(detached_ptr<item>&&) {
    debugmsg("Tried to attach to a vehicle base location");
}

auto vehicle_base_item_location::obtain_cost(const Character&, int, const item*) const -> int {
    debugmsg("Attempted to find the obtain cost of a vehicle part's base item");
    return 0;
}

auto vehicle_base_item_location::describe(const Character*, const item*) const -> std::string {
    return "Error: Vehicle base part";
}

auto contents_item_location::detach(item* it) -> detached_ptr<item> {

    detached_ptr<item> ret = container->contents.remove_top(it);
    container->on_contents_changed();
    return ret;
}

void contents_item_location::attach(detached_ptr<item>&& obj) {
    container->contents.insert_item(std::move(obj));
    container->on_contents_changed();
}

auto contents_item_location::is_loaded(const item*) const -> bool { return container->is_loaded(); }

void contents_item_location::on_changed(const item*) const {
    return container->on_contents_changed();
}


auto contents_item_location::where() const -> item_location_type {
    return item_location_type::container;
}

auto contents_item_location::obtain_cost(const Character& ch, int qty, const item* it) const
    -> int {
    if (container->get_use("holster")) {
        auto ptr = dynamic_cast<const holster_actor*>(
            container->type->get_use("holster")->get_actor_ptr());
        return dynamic_cast<const player*>(&ch)->item_handling_cost(*it, false, ptr->draw_cost);
    } else if (container->get_use("bandolier")) {
        auto ptr = dynamic_cast<const bandolier_actor*>(
            container->type->get_use("bandolier")->get_actor_ptr());
        return dynamic_cast<const player*>(&ch)->item_handling_cost(*it, false, ptr->draw_cost);
    }

    return INVENTORY_HANDLING_PENALTY + container->obtain_cost(ch, qty);
}

auto contents_item_location::bub_pos(const item*) const -> tripoint_bub_ms {
    return container->bub_pos();
}

auto contents_item_location::abs_pos(const item*) const -> tripoint_abs_ms {
    return container->abs_pos();
}

auto contents_item_location::get_dimension(const item*) const -> dimension_id {
    return dimension_id{}; // TODO
}

auto contents_item_location::describe(const Character*, const item*) const -> std::string {
    return string_format(_("inside %s"), container->tname());
}

auto contents_item_location::parent() const -> item* { return container; }

auto component_item_location::detach(item* it) -> detached_ptr<item> {
    return container->remove_component(*it);
}

void component_item_location::attach(detached_ptr<item>&& obj) {
    return container->add_component(std::move(obj));
}

partial_con_item_location::partial_con_item_location(
    const tripoint_bub_ms& position, const dimension_id& dim_id)
    : tile_item_location(bub_to_abs(position), dim_id) {}

partial_con_item_location::partial_con_item_location(
    const tripoint_abs_ms& position, const dimension_id& dim_id)
    : tile_item_location(position, dim_id) {}

auto partial_con_item_location::detach(item*) -> detached_ptr<item> {
    debugmsg("Tried to detach an item from a partial construction");
    return detached_ptr<item>();
}

void partial_con_item_location::attach(detached_ptr<item>&&) {
    debugmsg("Tried to attach an item to a partial construction");
}
