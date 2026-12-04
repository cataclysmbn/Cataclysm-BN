#pragma once

#include "activity/activity_actor.h"
#include "craft/craft_command.h"
#include "craft/crafting.h"
#include "game/location_ptr.h"
#include "item/item_handling_util.h"
#include "item/locations.h"
#include "item/pickup_token.h"
#include "map/mapdata.h"
#include "math/coordinates.h"
#include "math/point.h"
#include "units/units_energy.h"
#include "utils/memory_fast.h"
#include "utils/safe_reference.h"
#include "utils/type_id.h"

#include <optional>

class Creature;
class vehicle;
struct partial_con;

class aim_activity_actor: public activity_actor {
private:
    safe_reference<item> weapon;
    location_ptr<item> fake_weapon;
    units::energy bp_cost_per_shot = 0_J;
    int stamina_cost_per_shot = 0;

public:
    std::vector<tripoint_bub_ms> fin_trajectory;
    std::string action;
    int aif_duration = 0;           // Counts aim-and-fire duration
    bool aiming_at_critter = false; // Whether aiming at critter or a tile
    bool snap_to_target = false;
    bool shifting_view = false;
    tripoint_rel_ms initial_view_offset;
    /** Target UI requested to abort aiming */
    bool aborted = false;
    /** RELOAD_AND_SHOOT weapon is kept loaded by the activity */
    bool loaded_RAS_weapon = false;
    /** Item location for RAS weapon reload */
    safe_reference<item> reload_loc;
    /** if true abort if no targets are available when re-entering aiming ui after shooting */
    bool abort_if_no_targets = false;
    /**
     * Target UI requested to abort aiming and reload weapon
     * Implies aborted = true
     */
    bool reload_requested = false;
    /**
     * A friendly creature may enter line of fire during aim-and-shoot,
     * and that generates a warning to proceed/abort. If player decides to
     * proceed, that creature is saved in this vector to prevent the same warning
     * from popping up on the following turn(s).
     */
    std::vector<weak_ptr_fast<Creature>> acceptable_losses;

    aim_activity_actor();

    /** Aiming wielded gun */
    static auto use_wielded() -> std::unique_ptr<aim_activity_actor>;

    /** Aiming fake gun provided by a bionic */
    static auto use_bionic(detached_ptr<item>&& fake_gun, const units::energy& cost_per_shot)
        -> std::unique_ptr<aim_activity_actor>;

    /** Aiming gun provided by gear */
    static auto use_gear(item* gun) -> std::unique_ptr<aim_activity_actor>;

    /** Aiming fake gun provided by a mutation */
    static auto use_mutation(detached_ptr<item>&& fake_gun) -> std::unique_ptr<aim_activity_actor>;

    auto get_type() const -> activity_id override { return activity_id("ACT_AIM"); }

    void start(player_activity& act, Character& who) override;
    void do_turn(player_activity& act, Character& who) override;
    void finish(player_activity& act, Character& who) override;
    void canceled(player_activity& act, Character& who) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;

    auto get_weapon() -> item*;
    void restore_view();
    // Load/unload a RELOAD_AND_SHOOT weapon
    auto load_RAS_weapon() -> bool;
    void unload_RAS_weapon();
};

class autodrive_activity_actor: public activity_actor {
private:
    vehicle* player_vehicle = nullptr;

public:
    autodrive_activity_actor() = default;

    auto get_type() const -> activity_id override { return activity_id("ACT_AUTODRIVE"); }

    void start(player_activity& act, Character&) override;
    void do_turn(player_activity&, Character&) override;
    void canceled(player_activity&, Character&) override;
    void finish(player_activity& act, Character&) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class craft_activity_actor final: public activity_actor {
protected:
    const recipe* rec = nullptr;
    int batch_size = 1;
    int craft_counter = 0; // 0 to 10,000,000 — mirrors item's counter field
    tripoint_abs_ms location;

    std::vector<comp_selection<item_comp>> item_selections;
    std::vector<comp_selection<tool_comp>> tool_selections;

    bool tools_prepaid = false;
    bool is_long = false;
    bool is_valid = false;
    int last_turn_nr = -1;          // turn# when last do_turn ran; -1 = never set
    float cached_tools_mult = 0.0f; // 0 = not yet computed; set once in start()

    auto can_resume_with_internal(const activity_actor& other, const Character&) const
        -> bool override {
        const auto& c_actor = static_cast<const craft_activity_actor&>(other);
        return equivalent_activity(c_actor);
    }

    auto equivalent_activity(const craft_activity_actor& other) const -> bool {
        return location == other.location && rec == other.rec && batch_size == other.batch_size;
    }

public:
    craft_activity_actor() = default;
    explicit craft_activity_actor(
        const recipe* rec, int batch_size = 1, int craft_counter = 0,
        const tripoint_abs_ms& location = tripoint_abs_ms::zero(),
        std::vector<comp_selection<item_comp>> item_selections = {},
        std::vector<comp_selection<tool_comp>> tool_selections = {}, bool tools_prepaid = false,
        bool is_long = false);

    auto get_type() const -> activity_id override { return activity_id("ACT_CRAFT"); }

    void calc_all_moves(player_activity& act, Character& who) override;
    void start(player_activity& act, Character& who) override;
    void do_turn(player_activity& act, Character& who) override;
    void finish(player_activity& act, Character& who) override;
    void canceled(player_activity& /*act*/, Character& /*who*/) override {}

    auto get_recipe() const -> const recipe* { return rec; }
    auto get_batch_size() const -> int { return batch_size; }
    auto get_craft_counter() const -> int { return craft_counter; }
    auto get_location() const -> const tripoint_abs_ms& { return location; }
    auto are_tools_prepaid() const -> bool { return tools_prepaid; }

    auto get_progress_message(const player_activity& act, const Character& who) const
        -> act_progress_message override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;

private:
    auto find_in_progress_craft(const player_activity& act, Character& who) const -> item*;
    void do_complete_craft(player_activity& act, Character& who);
    void refresh_speed(
        player_activity& act, const Character& who, const item& craft_item,
        std::optional<bench_location> bench = std::nullopt) const;
};

class dig_activity_actor: public activity_actor {
private:
    int moves_total;
    /** location of the dig **/
    tripoint_bub_ms location;
    std::string result_terrain;
    tripoint_bub_ms byproducts_location;
    std::string byproducts_item_group;

    /**
     * Returns true if @p other and `this` are "equivalent" in the sense that
     *  `this` can be resumed instead of starting @p other.
     */
    auto equivalent_activity(const dig_activity_actor& other) const -> bool {
        return location == other.location && result_terrain == other.result_terrain
            && byproducts_location == other.byproducts_location
            && byproducts_item_group == other.byproducts_item_group;
    }

    /**
     * @pre @p other is a `dig_activity_actor`
     */
    auto can_resume_with_internal(const activity_actor& other, const Character&) const
        -> bool override {
        const dig_activity_actor& d_actor = static_cast<const dig_activity_actor&>(other);
        return equivalent_activity(d_actor);
    }

public:
    dig_activity_actor(
        int dig_moves, const tripoint_bub_ms& dig_loc, const std::string& resulting_ter,
        const tripoint_bub_ms& dump_loc, const std::string& dump_item_group)
        : moves_total(dig_moves),
          location(dig_loc),
          result_terrain(resulting_ter),
          byproducts_location(dump_loc),
          byproducts_item_group(dump_item_group) {}

    auto get_type() const -> activity_id override { return activity_id("ACT_DIG"); }

    void start(player_activity& act, Character&) override;
    void do_turn(player_activity&, Character&) override;
    void finish(player_activity& act, Character& who) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class dig_channel_activity_actor: public activity_actor {
private:
    int moves_total;
    /** location of the dig **/
    tripoint_bub_ms location;
    std::string result_terrain;
    tripoint_bub_ms byproducts_location;
    std::string byproducts_item_group;

    /**
     * Returns true if @p other and `this` are "equivalent" in the sense that
     *  `this` can be resumed instead of starting @p other.
     */
    auto equivalent_activity(const dig_channel_activity_actor& other) const -> bool {
        return location == other.location && result_terrain == other.result_terrain
            && byproducts_location == other.byproducts_location
            && byproducts_item_group == other.byproducts_item_group;
    }

    /**
     * @pre @p other is a `dig_activity_actor`
     */
    auto can_resume_with_internal(const activity_actor& other, const Character&) const
        -> bool override {
        const dig_channel_activity_actor& dc_actor = static_cast<const dig_channel_activity_actor&>(
            other);
        return equivalent_activity(dc_actor);
    }

public:
    dig_channel_activity_actor(
        int dig_moves, const tripoint_bub_ms& dig_loc, const std::string& resulting_ter,
        const tripoint_bub_ms& dump_loc, const std::string& dump_item_group)
        : moves_total(dig_moves),
          location(dig_loc),
          result_terrain(resulting_ter),
          byproducts_location(dump_loc),
          byproducts_item_group(dump_item_group) {}

    auto get_type() const -> activity_id override { return activity_id("ACT_DIG_CHANNEL"); }

    void start(player_activity& act, Character&) override;
    void do_turn(player_activity&, Character&) override;
    void finish(player_activity& act, Character& who) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class disassemble_activity_actor: public activity_actor {
private:
    std::vector<iuse_location> targets;
    tripoint_abs_ms pos;
    bool recursive = false;

public:
    disassemble_activity_actor() = default;
    disassemble_activity_actor(
        std::vector<iuse_location>&& targets, tripoint_abs_ms pos, bool recursive)
        : targets(std::move(targets)),
          pos(pos),
          recursive(recursive) {}
    ~disassemble_activity_actor() = default;

    auto get_type() const -> activity_id override { return activity_id("ACT_DISASSEMBLE"); }
    void calc_all_moves(player_activity& act, Character& who) override;
    void start(player_activity& act, Character& who) override;
    void do_turn(player_activity&, Character&) override;
    void finish(player_activity& act, Character& who) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;

    auto try_start_single(player_activity& act, Character& who) -> bool;
    void process_target(player_activity&, iuse_location& target);
};

class drop_activity_actor: public activity_actor {
private:
    std::list<pickup::act_item> items;
    bool force_ground = false;
    tripoint_rel_ms relpos;

public:
    drop_activity_actor() = default;
    drop_activity_actor(
        Character& ch, const drop_locations& items, bool force_ground,
        const tripoint_rel_ms& relpos);

    auto get_type() const -> activity_id override { return activity_id("ACT_DROP"); }

    void start(player_activity&, Character&) override;
    void do_turn(player_activity&, Character& who) override;
    void finish(player_activity&, Character&) override {};

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class hacking_activity_actor: public activity_actor {
private:
    bool using_bionic = false;

public:
    struct use_bionic {};

    hacking_activity_actor() = default;
    hacking_activity_actor(use_bionic);

    auto get_type() const -> activity_id override { return activity_id("ACT_HACKING"); }

    void start(player_activity& act, Character& who) override;
    void do_turn(player_activity&, Character&) override;
    void finish(player_activity& act, Character& who) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class hacksaw_activity_actor: public activity_actor {
public:
    explicit hacksaw_activity_actor(const tripoint_bub_ms& target, const safe_reference<item>& tool)
        : target(target),
          tool(tool) {};

    auto get_type() const -> activity_id override { return activity_id("ACT_HACKSAW"); }

    void start(player_activity& act, Character& who) override;
    void do_turn(player_activity& /*act*/, Character& who) override;
    void finish(player_activity& act, Character& who) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;

    // debugmsg causes a backtrace when fired during cata_test
    bool testing = false; // NOLINT(cata-serialize)
private:
    tripoint_bub_ms target;
    safe_reference<item> tool;

    auto can_resume_with_internal(const activity_actor& other, const Character& /*who*/) const
        -> bool override {
        const hacksaw_activity_actor& actor = static_cast<const hacksaw_activity_actor&>(other);
        return actor.target == target;
    }
};

class boltcutting_activity_actor: public activity_actor {
public:
    explicit boltcutting_activity_actor(
        const tripoint_bub_ms& target, const safe_reference<item> tool)
        : target(target),
          tool(tool) {};

    auto get_type() const -> activity_id override { return activity_id("ACT_BOLTCUTTING"); }

    void start(player_activity& act, Character& /*who*/) override;
    void do_turn(player_activity& /*act*/, Character& who) override;
    void finish(player_activity& act, Character& who) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;

    // debugmsg causes a backtrace when fired during cata_test
    bool testing = false;

private:
    tripoint_bub_ms target;
    safe_reference<item> tool;

    auto can_resume_with_internal(const activity_actor& other, const Character& /*who*/) const
        -> bool override {
        const boltcutting_activity_actor& actor = static_cast<const boltcutting_activity_actor&>(
            other);
        return actor.target == target && actor.tool == tool;
    }
};

class lockpick_activity_actor: public activity_actor {
private:
    int moves_total;
    safe_reference<item> lockpick;
    location_ptr<item> fake_lockpick;
    tripoint_abs_ms target;

    lockpick_activity_actor(
        int moves_total, safe_reference<item> lockpick, detached_ptr<item>&& fake_lockpick,
        const tripoint_abs_ms& target)
        : moves_total(moves_total),
          lockpick(lockpick),
          fake_lockpick(new fake_item_location()),
          target(target) {
        this->fake_lockpick = std::move(fake_lockpick);
    };

public:
    /** Use regular lockpick. 'target' is in global coords */
    static auto use_item(int moves_total, item& lockpick, const tripoint_abs_ms& target)
        -> std::unique_ptr<lockpick_activity_actor>;

    /** Use bionic lockpick. 'target' is in global coords */
    static auto use_bionic(detached_ptr<item>&& fake_lockpick, const tripoint_abs_ms& target)
        -> std::unique_ptr<lockpick_activity_actor>;

    auto get_type() const -> activity_id override { return activity_id("ACT_LOCKPICK"); }

    void start(player_activity& act, Character&) override;
    void do_turn(player_activity&, Character&) override;
    void finish(player_activity& act, Character& who) override;

    static auto is_pickable(const tripoint_bub_ms& p) -> bool;
    static auto select_location(avatar& you) -> std::optional<tripoint_bub_ms>;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class migration_cancel_activity_actor: public activity_actor {
public:
    migration_cancel_activity_actor() = default;

    auto get_type() const -> activity_id override { return activity_id("ACT_MIGRATION_CANCEL"); }

    void start(player_activity&, Character&) override {};
    void do_turn(player_activity& act, Character& who) override;
    void finish(player_activity&, Character&) override {};

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class move_items_activity_actor: public activity_actor {
private:
    std::vector<safe_reference<item>> target_items;
    std::vector<int> quantities;
    bool to_vehicle;
    tripoint_rel_ms relative_destination;

public:
    move_items_activity_actor(
        std::vector<item*> items, std::vector<int> quantities, bool to_vehicle,
        tripoint_rel_ms relative_destination)
        : quantities(quantities),
          to_vehicle(to_vehicle),
          relative_destination(relative_destination) {

        for (item*& it : items) { target_items.emplace_back(it); }
    }

    auto get_type() const -> activity_id override { return activity_id("ACT_MOVE_ITEMS"); }

    void start(player_activity&, Character&) override {};
    void do_turn(player_activity& act, Character& who) override;
    void finish(player_activity&, Character&) override {};


    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class toggle_gate_activity_actor: public activity_actor {
private:
    int moves_total;
    tripoint_bub_ms placement;

    /**
     * @pre @p other is a toggle_gate_activity_actor
     */
    auto can_resume_with_internal(const activity_actor& other, const Character&) const
        -> bool override {
        const toggle_gate_activity_actor& og_actor = static_cast<const toggle_gate_activity_actor&>(
            other);
        return placement == og_actor.placement;
    }

public:
    toggle_gate_activity_actor(int gate_moves, const tripoint_bub_ms& gate_placement)
        : moves_total(gate_moves),
          placement(gate_placement) {}

    auto get_type() const -> activity_id override { return activity_id("ACT_TOGGLE_GATE"); }

    void start(player_activity& act, Character&) override;
    void do_turn(player_activity&, Character&) override;
    void finish(player_activity& act, Character&) override;


    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class pickup_activity_actor: public activity_actor {
private:
    /** Target items and the quantities thereof */
    std::vector<pickup::pick_drop_selection> target_items;

    /**
     * Position of the character when the activity is started. This is
     * stored so that we can cancel the activity if the player moves
     * (e.g. if the player is in a moving vehicle). This should be null
     * if not grabbing from the ground.
     */
    std::optional<tripoint_bub_ms> starting_pos;

public:
    pickup_activity_actor(
        const std::vector<pickup::pick_drop_selection>& target_items,
        const std::optional<tripoint_bub_ms>& starting_pos)
        : target_items(target_items),
          starting_pos(starting_pos) {}

    auto get_type() const -> activity_id override { return activity_id("ACT_PICKUP"); }

    void start(player_activity&, Character&) override {};
    void do_turn(player_activity& act, Character& who) override;
    void finish(player_activity&, Character&) override {};


    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class stash_activity_actor: public activity_actor {
private:
    std::list<pickup::act_item> items;
    tripoint_rel_ms relpos;

public:
    stash_activity_actor() = default;
    stash_activity_actor(Character& ch, const drop_locations& items, const tripoint_rel_ms& relpos);

    auto get_type() const -> activity_id override { return activity_id("ACT_STASH"); }

    void start(player_activity&, Character&) override;
    void do_turn(player_activity&, Character& who) override;
    void finish(player_activity&, Character&) override {};

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class throw_activity_actor: public activity_actor {
private:
    safe_reference<item> target;
    std::optional<tripoint_bub_ms> blind_throw_from_pos;

public:
    throw_activity_actor() = default;
    throw_activity_actor(item& target, std::optional<tripoint_bub_ms> blind_throw_from_pos)
        : target(&target),
          blind_throw_from_pos(blind_throw_from_pos) {}
    ~throw_activity_actor() = default;

    auto get_type() const -> activity_id override { return activity_id("ACT_THROW"); }

    void start(player_activity&, Character&) override {};
    void do_turn(player_activity& act, Character& who) override;
    void finish(player_activity&, Character&) override {};

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};


class oxytorch_activity_actor: public activity_actor {
public:
    explicit oxytorch_activity_actor(
        const tripoint_bub_ms& target, const safe_reference<item>& tool)
        : target(target),
          tool(tool) {};

    auto get_type() const -> activity_id override { return activity_id("ACT_OXYTORCH"); }

    void start(player_activity& act, Character& who) override;
    void do_turn(player_activity& /*act*/, Character& who) override;
    void finish(player_activity& act, Character& who) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;

    // debugmsg causes a backtrace when fired during cata_test
    bool testing = false; // NOLINT(cata-serialize)
private:
    tripoint_bub_ms target;
    safe_reference<item> tool;

    auto can_resume_with_internal(const activity_actor& other, const Character& /*who*/) const
        -> bool override {
        const oxytorch_activity_actor& actor = static_cast<const oxytorch_activity_actor&>(other);
        return actor.target == target;
    }
};

class construction_activity_actor: public activity_actor {
private:
    tripoint_abs_ms target;
    partial_con* pc = nullptr;

public:
    explicit construction_activity_actor(const tripoint_abs_ms& target): target(target) {};

    auto get_type() const -> activity_id override { return activity_id("ACT_BUILD"); }

    void calc_all_moves(player_activity& act, Character& who) override;

    void start(player_activity& act, Character& who) override;
    void do_turn(player_activity& act, Character& who) override;
    void finish(player_activity& act, Character& who) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class assist_activity_actor: public activity_actor {
public:
    explicit assist_activity_actor() {};

    auto get_type() const -> activity_id override { return activity_id("ACT_ASSIST"); }

    void calc_all_moves(player_activity& /*act*/, Character& /*who*/) override {};

    void start(player_activity& act, Character& who) override;
    void do_turn(player_activity& /*act*/, Character& /*who*/) override {};
    void finish(player_activity& /*act*/, Character& /*who*/) override {};

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class salvage_activity_actor: public activity_actor {
private:
    iuse_locations targets;
    tripoint_abs_ms pos;
    bool mute_prompts = false;

public:
    salvage_activity_actor() = default;
    salvage_activity_actor(iuse_locations&& targets, tripoint_abs_ms pos)
        : targets(std::move(targets)),
          pos(pos) {}

    ~salvage_activity_actor() = default;

    auto get_type() const -> activity_id override { return activity_id("ACT_LONGSALVAGE"); }

    void calc_all_moves(player_activity& /*act*/, Character& /*who*/) override;

    void start(player_activity& act, Character& who) override;
    void do_turn(player_activity& /*act*/, Character& /*who*/) override;
    void finish(player_activity& /*act*/, Character& /*who*/) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};

class enchant_activity_actor: public activity_actor {
private:
    safe_reference<item> target;
    furn_str_id furn;
    std::string enchanter_id;
    int moves_total;

public:
    enchant_activity_actor() = default;
    enchant_activity_actor(item& target, furn_str_id furn, std::string enchanter_id, int moves)
        : target(&target),
          furn(furn),
          enchanter_id(enchanter_id),
          moves_total(moves) {}
    ~enchant_activity_actor() = default;

    auto get_type() const -> activity_id override { return activity_id("ACT_ENCHANT"); }

    void start(player_activity&, Character&) override;
    void do_turn(player_activity& act, Character& who) override;
    void finish(player_activity& act, Character& who) override;

    void serialize(JsonOut& jsout) const override;
    static auto deserialize(JsonIn& jsin) -> std::unique_ptr<activity_actor>;
};
