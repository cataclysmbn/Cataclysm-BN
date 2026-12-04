#pragma once

#include "event/event_bus.h"
#include "event/event_statistics.h"
#include "game/calendar.h"
#include "utils/cata_variant.h"
#include "utils/enums.h"
#include "utils/json.h"
#include "utils/string_id.h"
#include "utils/translations.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class JsonIn;
class JsonObject;
class JsonOut;
class achievements_tracker;
class requirement_watcher;
class stats_tracker;
class kill_tracker;
namespace cata {
class event;
} // namespace cata
struct achievement_requirement;
template <typename E> struct enum_traits;

enum class achievement_comparison {
    less_equal,
    greater_equal,
    anything,
    last,
};

template <> struct enum_traits<achievement_comparison> {
    static constexpr achievement_comparison last = achievement_comparison::last;
};

enum class achievement_completion { pending, completed, failed, last };

template <> struct enum_traits<achievement_completion> {
    static constexpr achievement_completion last = achievement_completion::last;
};

class achievement {
public:
    achievement() = default;

    void load(const JsonObject&, const std::string&);
    void check() const;
    static void load_achievement(const JsonObject&, const std::string&);
    static void finalize();
    static void check_consistency();
    static auto get_all() -> const std::vector<achievement>&;
    static void reset();
    auto ui_text(achievement_completion completion, const kill_tracker& kt) const -> std::string;
    auto skill_ui_text() const -> std::string;
    auto kill_ui_text(achievement_completion completion, const kill_tracker& kt) const
        -> std::string;

    string_id<achievement> id;
    bool was_loaded = false;

    auto name() const -> const translation& { return name_; }

    auto description() const -> const translation& { return description_; }

    auto hidden_by() const -> const std::vector<string_id<achievement>>& { return hidden_by_; }

    class time_bound {
    public:
        friend class achievement;
        enum class epoch { cataclysm, game_start, last };

        void deserialize(JsonIn&);
        void check(const string_id<achievement>&) const;
        auto time_ui_text(const achievement_completion) const -> std::string;

        auto target() const -> time_point;
        auto comparison() const -> achievement_comparison;

    private:
        achievement_comparison comparison_;
        epoch epoch_;
        time_duration period_;
    };

    auto time_constraint() const -> const std::optional<time_bound>& { return time_constraint_; }
    auto kill_requirements() const
        -> const std::map<mtype_id, std::pair<achievement_comparison, int>>& {
        return kill_requirements_;
    }
    auto species_kill_requirements() const
        -> const std::map<species_id, std::pair<achievement_comparison, int>>& {
        return species_kill_requirements_;
    }
    auto skill_requirements() const
        -> const std::map<skill_id, std::pair<achievement_comparison, int>>& {
        return skill_requirements_;
    }
    auto requirements() const -> const std::vector<achievement_requirement>& {
        return requirements_;
    }

private:
    translation name_;
    translation description_;
    std::vector<string_id<achievement>> hidden_by_;
    std::optional<time_bound> time_constraint_;
    std::map<skill_id, std::pair<achievement_comparison, int>> skill_requirements_;
    std::map<mtype_id, std::pair<achievement_comparison, int>> kill_requirements_;
    std::map<species_id, std::pair<achievement_comparison, int>> species_kill_requirements_;
    std::vector<achievement_requirement> requirements_;

    /** Retrieves kill requirement JsonObjects and feeds it to add_skill_requirement*/
    void add_kill_requirements(const JsonObject& jo, const std::string& src);
    /** Organizes variables provided and adds kill_requirements to achievements*/
    void add_kill_requirement(const JsonObject& inner, const std::string& src);
    /** Retrieves skill requirement JsonObjects and feeds it to add_skill_requirement*/
    void add_skill_requirements(const JsonObject& jo, const std::string& src);
    /** Organizes variables provided and adds skill_requirements to achievements*/
    void add_skill_requirement(const JsonObject& inner, const std::string& src);
};


struct achievement_requirement {
    string_id<event_statistic> statistic;
    achievement_comparison comparison;
    int target;
    bool becomes_false = false;

    void deserialize(JsonIn& jin);
    void finalize();
    void check(const string_id<achievement>& id) const;
    auto satisifed_by(const cata_variant& v) const -> bool;
};


template <> struct enum_traits<achievement::time_bound::epoch> {
    static constexpr achievement::time_bound::epoch last = achievement::time_bound::epoch::last;
};

// Once an achievement is either completed or failed it is stored as an
// achievement_state
struct achievement_state {
    // The final state
    achievement_completion completion;

    // When it became that state
    time_point last_state_change;

    // The values for each requirement at the time of completion or failure
    std::vector<cata_variant> final_values;

    auto ui_text(const achievement*, const kill_tracker& kt) const -> std::string;

    void serialize(JsonOut&) const;
    void deserialize(JsonIn&);
};

class achievement_tracker {
public:
    // Non-movable because requirement_watcher stores a pointer to us
    achievement_tracker(const achievement_tracker&) = delete;
    auto operator=(const achievement_tracker&) -> achievement_tracker& = delete;

    achievement_tracker(const achievement& a, achievements_tracker& tracker, stats_tracker& stats);

    void set_requirement(requirement_watcher* watcher, bool is_satisfied);

    auto has_failed() const -> bool;
    auto current_values() const -> std::vector<cata_variant>;
    auto ui_text() const -> std::string;

private:
    const achievement* achievement_;
    achievements_tracker* tracker_;
    std::vector<std::unique_ptr<requirement_watcher>> watchers_;

    // sorted_watchers_ maintains two sets of watchers, categorised by
    // whether they watch a satisfied or unsatisfied requirement.  This
    // allows us to check whether the achievment is met on each new stat
    // value in O(1) time.
    std::array<std::unordered_set<requirement_watcher*>, 2> sorted_watchers_;
};

class achievements_tracker: public event_subscriber {
public:
    // Non-movable because achievement_tracker stores a pointer to us
    achievements_tracker(const achievements_tracker&) = delete;
    auto operator=(const achievements_tracker&) -> achievements_tracker& = delete;

    achievements_tracker(
        stats_tracker&, kill_tracker&,
        const std::function<void(const achievement*)>& achievement_attained_callback);
    ~achievements_tracker() override;

    // Return kill tracker pointer (only matters for testing)
    auto kills() const -> const kill_tracker*;

    // Return all scores which are valid now and existed at game start
    auto valid_achievements() const -> std::vector<const achievement*>;

    void report_achievement(const achievement*, achievement_completion);

    auto is_completed(const string_id<achievement>&) const -> achievement_completion;
    auto is_hidden(const achievement*) const -> bool;
    auto ui_text_for(const achievement*) const -> std::string;

    void clear();
    void notify(const cata::event&) override;

    void serialize(JsonOut&) const;
    void deserialize(JsonIn&);

private:
    void init_watchers();

    stats_tracker* stats_ = nullptr;
    kill_tracker* kill_tracker_ = nullptr;
    std::function<void(const achievement*)> achievement_attained_callback_;

    // Class invariant: each valid achievement has exactly one of a watcher
    // (if it's pending) or a status (if it's completed or failed).
    std::unordered_map<string_id<achievement>, achievement_tracker> trackers_;
    std::unordered_map<string_id<achievement>, achievement_state> achievements_status_;
};

/** Checks if time requirements for achievements are satisfied, have failed, or are pending.*/
auto time_req_completed(const achievement& ach) -> achievement_completion;
/** Checks if kill requirements for achievements are satisfied, have failed, or are pending.*/
auto kill_req_completed(const achievement& ach, const kill_tracker& kt) -> achievement_completion;
/** Checks if skill requirements for achievements are satisfied, or are pending.*/
auto skill_req_completed(const achievement& ach) -> achievement_completion;

/** Uses comparator supplied to compare target and supplied value. Only works on integers.*/
auto ach_compare(const achievement_comparison symbol, const int target, const int to_compare)
    -> bool;
