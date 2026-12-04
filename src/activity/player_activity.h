#pragma once

#include "activity/activity_actor.h"
#include "activity/activity_speed.h"
#include "math/point.h"
#include "utils/enums.h"
#include "utils/memory_fast.h"
#include "utils/safe_reference.h"
#include "utils/type_id.h"

#include <climits>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

class Character;
class JsonIn;
class JsonOut;
class avatar;
class monster;
class player;
class translation;
class activity_ptr;
class npc;

auto activity_uses_calendar_duration_progress(const activity_id& id) -> bool;

class player_activity {
private:
    activity_id type;
    std::unique_ptr<activity_actor> actor;

    std::set<distraction_type> ignored_distractions;

    friend activity_ptr;
    /** This keeps track of if the activity is currently running so we can avoid deleting it until
     * it's done. */
    bool active = false;

    /** Unlocks the activity, or deletes it if it's already gone. */
    void resolve_active();

    std::vector<weak_ptr_fast<npc>> assistants_;
    // Cuz game code is borked
    std::set<int> assistants_ids_;

public:
    /** Total number of moves required to complete the activity */
    int moves_total = 0;
    /** The number of moves remaining in this activity before it is complete. */
    int moves_left = 0;
    /** Controls whether this activity can be cancelled with 'pause' action */
    bool interruptable_with_kb = true;

    activity_speed speed;

    // The members in the following block are deprecated, prefer creating a new
    // activity_actor.
    int index = 0;
    /**
     *   An activity specific value.
     *   DO NOT USE FOR ITEM INDEX
     */
    int position = 0;
    std::string name;
    std::vector<safe_reference<item>> targets;
    std::vector<int> values;
    std::vector<std::string> str_values;
    std::vector<tripoint_abs_ms> coords;
    std::unordered_set<tripoint_abs_ms> coord_set;
    std::vector<weak_ptr_fast<monster>> monsters;
    tripoint_abs_ms placement;

    bool no_drink_nearby_for_auto_consume = false;
    bool no_food_nearby_for_auto_consume = false;
    /** If true, the activity will be auto-resumed next time the player attempts
     *  an identical activity. This value is set dynamically.
     */
    bool auto_resume = false;


    player_activity();
    // This constructor does not work with activites using the new activity_actor system
    // TODO: delete this constructor once migration to the activity_actor system is complete
    player_activity(
        activity_id, int turns = 0, int Index = -1, int pos = INT_MIN,
        const std::string& name_in = "");
    ~player_activity();
    /**
     * Create a new activity with the given actor
     */
    // player_activity( const activity_actor &actor );
    player_activity(std::unique_ptr<activity_actor>&& actor);

    player_activity(player_activity&&) = default;
    auto operator=(player_activity&&) -> player_activity& = default;

    explicit operator bool() const { return !type.is_null(); }
    auto is_null() const -> bool { return type.is_null(); }

    auto get_moves_left() const -> int {
        if (actor) { return actor->progress.get_moves_left(); }
        return moves_left;
    }

    auto complete() const -> bool {
        if (actor) { return actor->progress.complete(); }
        return moves_left <= 0;
    }
    // Wrapper func to return assistants array properly
    auto assistants() -> std::vector<weak_ptr_fast<npc>>&;
    /*
     * Members to work with activity_actor.
     */

    /**
     * If this returns true, the action can be continued without
     * starting from scratch again (see player::backlog). This is only
     * possible if the player start the very same activity (with the same
     * parameters) again.
     */
    auto is_suspendable() const -> bool { return type->suspendable(); }

    auto is_multi_type() const -> bool { return type->multi_activity(); }

    /** This replaces the former usage `act.type = ACT_NULL` */
    void set_to_null();

    auto id() const -> const activity_id& { return type; }
    auto rooted() const -> bool { return type != activity_id::NULL_ID() && type->rooted(); }
    auto time_skip() const -> bool { return type != activity_id::NULL_ID() && type->time_skip(); }
    auto light_affected() const -> bool {
        return type != activity_id::NULL_ID() && type->light_affected();
    }

    // Question to ask when the activity is to be stopped,
    // e.g. "Stop doing something?", already translated.
    auto get_stop_phrase() const -> std::string { return type->stop_phrase(); }

    auto get_verb() const -> const translation& { return type->verb(); }

    auto get_rest_amount() const -> float { return type->rest_amount(); }

    auto get_suppress_comfort() const -> bool { return type->suppress_comfort(); }

    auto get_value(size_t index, int def = 0) const -> int;
    auto get_str_value(size_t index, const std::string& def = "") const -> std::string;

    /*
     * Bunch of functioins to calculate speed factors based on certain conditions
     * Most of those are quite self-explanatory by the name
     */

    void init_all_moves(Character& who);

    // Calculates speed factors that may change every turn
    void calc_moves(const Character& who) { speed.calc_moves(who); }

    // Fills assistant vector with applicable assistants
    void get_assistants(const Character& who);
    static auto get_assistants(const Character& who, unsigned short max)
        -> std::vector<weak_ptr_fast<npc>>;

    /**
     * Helper that returns an activity specific progress message.
     */
    auto get_progress_message(const avatar& u) const -> std::optional<std::string>;

    void serialize(JsonOut& json) const;
    void deserialize(JsonIn& jsin);

    /**
     * Preform necessary initialization to start or resume the activity. Must be
     * called whenever a Character starts a new activity.
     * When resuming an activity, do not call activity_actor::start
     */
    void start_or_resume(Character& who, bool resuming);

    /**
     * Performs the activity for a single turn. If the activity is complete
     * at the end of the turn, do_turn also executes whatever actions, if
     * any, are needed to conclude the activity.
     */
    void do_turn(player& p);

    /**
     * Performs activity-specific cleanup when Character::cancel_activity() is called
     */
    void canceled(Character& who);

    /**
     * Returns true if activities are similar enough that this activity
     * can be resumed instead of starting the other activity.
     */
    auto can_resume_with(const player_activity& other, const Character& who) const -> bool;

    auto is_distraction_ignored(distraction_type type) const -> bool;
    void ignore_distraction(distraction_type type);
    void allow_distractions();
    void inherit_distractions(const player_activity&);

    /// Add a tool to the activity. PSEUDO items (fake/temporary items) are automatically skipped.
    void add_tool(item* it);
    /// Get the tools vector (read-only access)
    auto get_tools() const -> const std::vector<safe_reference<item>>& { return tools_; }
    /// Get the tools vector (read-write access for internal use)
    auto get_tools_mut() -> std::vector<safe_reference<item>>& { return tools_; }

private:
    std::vector<safe_reference<item>> tools_;
};
