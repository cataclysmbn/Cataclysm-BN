#pragma once

#include "catalua/catalua_type_operators.h"
#include "character/character_stat.h"
#include "utils/enum_traits.h"
#include "utils/string_id.h"
#include "utils/translations.h"
#include "utils/type_id.h"

#include <optional>
#include <string>

class JsonObject;
class activity_type;
class player;
class player_activity;
using activity_id = string_id<activity_type>;

/** @relates string_id */
template <> auto string_id<activity_type>::obj() const -> const activity_type&;

/** Controls which (if any) performance-bubble shrink applies while this activity is running. */
enum class activity_bubble_effect : int {
    none,   ///< No bubble resize (default).
    mobile, ///< Shrink to ACTIVITY_MOBILE_BUBBLE_SIZE (player is moving/working).
    idle,   ///< Shrink to ACTIVITY_IDLE_BUBBLE_SIZE (player is stationary/waiting).
    last,
};

template <> struct enum_traits<activity_bubble_effect> {
    static constexpr activity_bubble_effect last = activity_bubble_effect::last;
};


template <typename T> struct activity_req {
    const T req;
    const float mod;
    const int threshold;

    activity_req(const T& req, float mod, int threshold)
        : req(req),
          mod(mod),
          threshold(threshold) {}

    // Somewhat balanced default values to reference

    activity_req(const quality_id& req, int threshold)
        : req(req),
          mod(10.0f),
          threshold(threshold) {}
    activity_req(const quality_id& req): req(req), mod(10.0f), threshold(0) {}

    activity_req(const skill_id& req, int threshold): req(req), mod(0.0f), threshold(threshold) {}
    activity_req(const skill_id& req): req(req), mod(0.0f), threshold(0) {}

    activity_req(const character_stat& req, int threshold)
        : req(req),
          mod(1.0f),
          threshold(threshold) {}
    activity_req(const character_stat& req): req(req), mod(1.0f), threshold(8) {}
};

/** A class that stores constant information that doesn't differ between activities of the same type
 */
class activity_type {
private:
    activity_id id_;
    bool rooted_ = false;
    translation verb_ = to_translation("THIS IS A BUG");
    bool suspendable_ = true;
    bool no_resume_ = false;
    bool multi_activity_ = false;
    bool refuel_fires = false;
    bool auto_needs = false;
    bool special_ = false;
    bool time_skip_ = false;
    bool complex_moves_ = false;
    bool bench_affected_ = false;
    bool light_affected_ = false;
    bool skill_affected_ = false;
    bool speed_affected_ = false;
    bool stats_affected_ = false;
    bool tools_affected_ = false;
    bool morale_affected_ = false;
    bool morale_blocked_ = false;
    bool verbose_tooltip_ = true;
    unsigned short max_assistants_ = 0;
    float rest_amount_ = 0.0f;
    bool suppress_comfort_lines_ = false;
    activity_bubble_effect bubble_effect_ = activity_bubble_effect::none;

public:
    std::vector<activity_req<character_stat>> stats;
    std::vector<activity_req<skill_id>> skills;
    std::vector<activity_req<quality_id>> qualities;

    auto id() const -> const activity_id& { return id_; }
    auto rooted() const -> bool { return rooted_; }
    auto suspendable() const -> bool { return suspendable_; }
    auto stop_phrase() const -> std::string;
    auto verb() const -> const translation& { return verb_; }
    auto no_resume() const -> bool { return no_resume_; }
    auto multi_activity() const -> bool { return multi_activity_; }

    /*
     * "Special" activities do not use basic logic
     * instead those rely on their own unique spagett
     */
    inline auto special() const -> bool { return special_; }
    /// Whether a skip window may run this activity, see game::can_activity_fixed_window_skip.
    auto time_skip() const -> bool { return time_skip_; }
    inline auto complex_moves() const -> bool { return complex_moves_; }
    inline auto assistable() const -> bool { return max_assistants_ > 0; }
    inline auto bench_affected() const -> bool { return bench_affected_; }
    inline auto light_affected() const -> bool { return light_affected_; }
    inline auto skill_affected() const -> bool { return skill_affected_; }
    inline auto stats_affected() const -> bool { return stats_affected_; }
    inline auto speed_affected() const -> bool { return speed_affected_; }
    inline auto tools_affected() const -> bool { return tools_affected_; }
    inline auto morale_affected() const -> bool { return morale_affected_; }
    inline auto morale_blocked() const -> bool { return morale_blocked_; }
    inline auto verbose_tooltip() const -> bool { return verbose_tooltip_; }
    inline auto rest_amount() const -> float { return rest_amount_; }
    inline auto suppress_comfort() const -> bool { return suppress_comfort_lines_; }
    inline auto bubble_effect() const -> activity_bubble_effect { return bubble_effect_; }

    inline auto max_assistants() const -> unsigned short { return max_assistants_; }
    /**
     * If true, player will refuel one adjacent fire if there is firewood spot adjacent.
     */
    auto will_refuel_fires() const -> bool { return refuel_fires; }
    /**
     * If true, player will automatically consume from relevant auto-eat/drink zones during activity
     */
    auto valid_auto_needs() const -> bool { return auto_needs; }
    void call_do_turn(player_activity*, player*) const;
    /** Returns whether it had a finish function or not */
    auto call_finish(player_activity*, player*) const -> bool;

    /** JSON stuff */
    static void load(const JsonObject& jo);
    static void check_consistency();
    static void reset();

    LUA_TYPE_OPS(activity_type, id_);
};
