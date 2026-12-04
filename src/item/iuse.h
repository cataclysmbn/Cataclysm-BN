#pragma once

#include "math/coordinates.h"
#include "units/units.h"
#include "utils/clone_ptr.h"
#include "utils/translations.h"
#include "utils/type_id.h"

#include <memory>
#include <string>
#include <vector>

class map;
class Character;
class JsonObject;
class item;
class monster;
class player;
struct iteminfo;
template <typename T> class ret_val;
struct tripoint;

// iuse methods returning a bool indicating whether to consume a charge of the item being used.
namespace iuse {
// FOOD AND DRUGS (ADMINISTRATION)
auto sewage(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto honeycomb(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto alcohol_weak(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto alcohol_medium(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto alcohol_strong(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto xanax(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto antibiotic(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto eyedrops(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto fungicide(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto antifungal(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto antiparasitic(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto anticonvulsant(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto meth(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto vaccine(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto poison(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto meditate(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto thorazine(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto prozac(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto sleep(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto datura(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto flumed(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto flusleep(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto inhaler(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto blech(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto blech_because_unclean(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto plantblech(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto purifier(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto purify_iv(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto purify_smart(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto marloss(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto marloss_seed(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto marloss_gel(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto mycus(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto petfood(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto antiasthmatic(player*, item*, bool, const tripoint_bub_ms&) -> int;
// TOOLS
auto amputate(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto extinguisher(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto hammer(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto water_purifier(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto directional_antenna(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto radio_off(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto radio_on(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto noise_emitter_off(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto noise_emitter_on(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto note_bionics(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto ma_manual(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto crowbar(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto makemound(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto dig(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto dig_channel(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto fill_pit(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto clear_rubble(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto siphon(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto jackhammer(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto pickaxe(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto burrow(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto geiger(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto teleport(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto can_goo(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto throwable_extinguisher_act(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto directional_hologram(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto capture_monster_veh(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto capture_monster_act(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto debug_grenade(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto debug_grenade_act(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto c4(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto c4_breaching(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto arrow_flammable(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto acidbomb_act(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto grenade_inc_act(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto molotov_lit(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto firecracker_pack(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto firecracker_pack_act(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto firecracker(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto firecracker_act(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto mininuke(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto pheromone(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto pick_lock(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto portal(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto tazer(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto tazer2(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto mp3_on(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto rpgdie(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto dive_tank(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto gasmask(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto portable_game(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto vibe(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto vortex(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto dog_whistle(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto call_of_tindalos(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto blood_draw(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto mind_splicer(player*, item*, bool, const tripoint_bub_ms&) -> int;
void cut_log_into_planks(player&);
auto lumber(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto chop_tree(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto chop_logs(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto oxytorch(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto hacksaw(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto boltcutters(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto mop(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto spray_can(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto towel(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto unfold_generic(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto adrenaline_injector(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto jet_injector(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto stimpack(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto contacts(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto talking_doll(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto bell(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto seed(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto oxygen_bottle(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto radio_mod(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto remove_all_mods(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto good_fishing_spot(const tripoint_bub_ms&) -> int;
auto fishing_rod(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto fish_trap(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto gun_clean(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto gun_repair(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto gunmod_attach(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto toolmod_attach(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto unpack_item(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto pack_cbm(player* p, item* it, bool, const tripoint_bub_ms&) -> int;
auto pack_item(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto radglove(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto robotcontrol(player*, item*, bool, const tripoint_bub_ms&) -> int;
// Helper for validating a potential taget of robot control
auto robotcontrol_can_target(player*, const monster&) -> bool;
auto einktabletpc(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto camera(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto ehandcuffs(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto foodperson(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto tow_attach(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto cable_attach(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto shavekit(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto hairkit(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto weather_tool(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto ladder(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto solarpack(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto solarpack_off(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto weak_antibiotic(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto strong_antibiotic(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto melatonin_tablet(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto coin_flip(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto play_game(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto magic_8_ball(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto toggle_heats_food(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto toggle_ups_charging(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto report_grid_charge(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto report_grid_connections(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto modify_grid_connections(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto report_fluid_grid_connections(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto modify_fluid_grid_connections(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto bullet_vibe_on(player*, item*, bool, const tripoint_bub_ms&) -> int;

// MACGUFFINS

auto radiocar(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto radiocaron(player*, item*, bool, const tripoint_bub_ms&) -> int;
auto radiocontrol(player*, item*, bool, const tripoint_bub_ms&) -> int;

auto autoclave(player*, item*, bool, const tripoint_bub_ms&) -> int;

auto remoteveh(player*, item*, bool, const tripoint_bub_ms&) -> int;

auto craft(player*, item*, bool, const tripoint_bub_ms&) -> int;

auto disassemble(player*, item*, bool, const tripoint_bub_ms&) -> int;

// ARTIFACTS
/* This function is used when an artifact is activated.
   It examines the item's artifact-specific properties.
   See artifact.h for a list.                        */
auto artifact(player*, item*, bool, const tripoint_bub_ms&) -> int;

// Helper for listening to music, might deserve a better home, but not sure where.
void play_music(player& p, const tripoint_bub_ms& source, int volume, int max_morale);
auto towel_common(player*, item*, bool) -> int;

// Helper for handling pesky wannabe-artists
auto handle_ground_graffiti(
    player& p, item* it, const std::string& prefix, const tripoint_bub_ms& where) -> int;

// Helper for wood chopping
auto chop_moves(Character& ch, item& tool) -> int;

// LEGACY
auto cauterize_hotplate(player*, item*, bool, const tripoint_bub_ms&) -> int;

} // namespace iuse

void remove_radio_mod(item& it, player& p);


using use_function_pointer = int (*)(player*, item*, bool, const tripoint_bub_ms&);

class iuse_actor {
protected:
    iuse_actor(const std::string& type, int cost = -1): type(type), cost(cost) {}
    bool use_local_display_name = false;
    translation display_name;

public:
    /**
     * The type of the action. It's not translated. Different iuse_actor instances may have the
     * same type, but different data.
     */
    const std::string type;

    /** Units of ammo required per invocation (or use value from base item if negative) */
    int cost;

    virtual ~iuse_actor() = default;
    virtual void load(const JsonObject& jo) = 0;
    virtual auto use(player&, item&, bool, const tripoint_bub_ms&) const -> int = 0;
    virtual auto can_use(const Character&, const item&, bool, const tripoint_bub_ms&) const
        -> ret_val<bool>;
    virtual void info(const item&, std::vector<iteminfo>&) const {}
    virtual auto activatable() const -> bool { return true; }
    /**
     * Returns a deep copy of this object. Example implementation:
     * \code
     * class my_iuse_actor {
     *     std::unique_ptr<iuse_actor> clone() const override {
     *         return std::make_unique<my_iuse_actor>( *this );
     *     }
     * };
     * \endcode
     * The returned value should behave like the original item and must have the same type.
     */
    virtual auto clone() const -> std::unique_ptr<iuse_actor> = 0;
    /**
     * Returns whether the actor is valid (exists in the generator).
     */
    virtual auto is_valid() const -> bool;
    /**
     * Returns the translated name of the action. It is used for the item action menu.
     */
    virtual auto get_name() const -> std::string;

    void set_name(const translation& name) {
        use_local_display_name = true;
        display_name = name;
    }

    /**
     * Finalizes the actor. Must be called after all items are loaded.
     */
    virtual void finalize(const itype_id& /*my_item_type*/) {}
    /**
     * Checks the actor.
     */
    virtual auto check() const -> std::string { return ""; }

    virtual void on_spawned(item&) const {}
    virtual void on_placed(item&, const tripoint_abs_ms&) const {}
};

struct use_function {
protected:
    cata::clone_ptr<iuse_actor> actor;

public:
    use_function() = default;
    use_function(const std::string& type, use_function_pointer f);
    use_function(std::unique_ptr<iuse_actor> f): actor(std::move(f)) {}

    auto call(player&, item&, bool, const tripoint_bub_ms&) const -> int;
    auto can_call(const Character&, const item&, bool t, const tripoint_bub_ms& pos) const
        -> ret_val<bool>;
    auto activatable() const -> bool { return actor->activatable(); }

    auto get_actor_ptr() -> iuse_actor* { return actor.get(); }

    auto get_actor_ptr() const -> const iuse_actor* { return actor.get(); }

    explicit operator bool() const { return actor != nullptr; }

    /** @return See @ref iuse_actor::type */
    auto get_type() const -> std::string;
    /** @return See @ref iuse_actor::get_name */
    auto get_name() const -> std::string;
    /** @return Used by @ref item::info to get description of the actor */
    void dump_info(const item&, std::vector<iteminfo>&) const;
};
