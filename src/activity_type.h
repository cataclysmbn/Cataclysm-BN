#pragma once

#include <optional>
#include <string>

#include "catalua_type_operators.h"
#include "character_stat.h"
#include "enum_traits.h"
#include "ret_val.h"
#include "utils/string_id.h"
#include "translations.h"
#include "type_id.h"

class JsonObject;
class activity_speed;
class activity_type;
class Character;
class player;
class player_activity;
using activity_id = string_id<activity_type>;

/** @relates string_id */
template<>
const activity_type &string_id<activity_type>::obj() const;

/** Controls which (if any) performance-bubble shrink applies while this activity is running. */
enum class activity_bubble_effect : int {
    none,      ///< No bubble resize (default).
    mobile,    ///< Shrink to ACTIVITY_MOBILE_BUBBLE_SIZE (player is moving/working).
    idle,      ///< Shrink to ACTIVITY_IDLE_BUBBLE_SIZE (player is stationary/waiting).
    last,
};

template<>
struct enum_traits<activity_bubble_effect> {
    static constexpr activity_bubble_effect last = activity_bubble_effect::last;
};



template<typename T>
struct activity_req {
    const T req;
    const float mod;
    const int threshold;

    activity_req( const T &req, float mod, int threshold )
        : req( req ), mod( mod ), threshold( threshold ) {
    }

    //Somewhat balanced default values to reference

    activity_req( const quality_id &req, int threshold )
        : req( req ), mod( 10.0f ), threshold( threshold ) {
    }
    activity_req( const quality_id &req )
        : req( req ), mod( 10.0f ), threshold( 0 ) {
    }

    activity_req( const skill_id &req, int threshold )
        : req( req ), mod( 0.0f ), threshold( threshold ) {
    }
    activity_req( const skill_id &req )
        : req( req ), mod( 0.0f ), threshold( 0 ) {
    }

    activity_req( const character_stat &req, int threshold )
        : req( req ), mod( 1.0f ), threshold( threshold ) {
    }
    activity_req( const character_stat &req )
        : req( req ), mod( 1.0f ), threshold( 8 ) {
    }
};

/** A class that stores constant information that doesn't differ between activities of the same type */
class activity_type
{
    private:
        activity_id id_;
        bool rooted_ = false;
        translation verb_ = to_translation( "THIS IS A BUG" );
        bool suspendable_ = true;
        bool no_resume_ = false;
        bool multi_activity_ = false;
        bool refuel_fires = false;
        bool auto_needs = false;
        bool special_ = false;
        bool time_skip_ = false;
        bool complex_moves_ = false;
        bool bench_affected_ = false;
        bool vision_affected_ = false;
        bool skill_affected_ = false;
        bool speed_affected_ = false;
        bool stats_affected_ = false;
        bool tools_affected_ = false;
        bool morale_affected_ = false;
        bool verbose_tooltip_ = true;
        unsigned short max_assistants_ = 0;
        std::optional<float> vision_interrupts_ = std::nullopt;
        std::optional<int16_t> morale_interrupts_ = std::nullopt;
        std::optional<int16_t> total_speed_interrupts_ = std::nullopt;
        bool has_interrupts_ = vision_interrupts_ || morale_interrupts_ || total_speed_interrupts_;
        float rest_amount_ = 0.0f;
        bool suppress_comfort_lines_ = false;
        activity_bubble_effect bubble_effect_ = activity_bubble_effect::none;

    public:
        std::vector<activity_req<character_stat>> stats;
        std::vector<activity_req<skill_id>> skills;
        std::vector<activity_req<quality_id>> qualities;

        const activity_id &id() const {
            return id_;
        }
        bool rooted() const {
            return rooted_;
        }
        bool suspendable() const {
            return suspendable_;
        }
        std::string stop_phrase() const;
        const translation &verb() const {
            return verb_;
        }
        bool no_resume() const {
            return no_resume_;
        }
        bool multi_activity() const {
            return multi_activity_;
        }

        /*
         * "Special" activities do not use basic logic
         * instead those rely on their own unique spagett
        */
        inline bool special() const {
            return special_;
        }
        /// Whether a skip window may run this activity, see game::can_activity_fixed_window_skip.
        auto time_skip() const -> bool {
            return time_skip_;
        }
        inline bool complex_moves() const {
            return complex_moves_;
        }
        inline bool assistable() const {
            return max_assistants_ > 0;
        }
        inline bool bench_affected() const {
            return bench_affected_;
        }
        inline bool vision_affected() const {
            return vision_affected_;
        }
        inline bool skill_affected() const {
            return skill_affected_;
        }
        inline bool stats_affected() const {
            return stats_affected_;
        }
        inline bool speed_affected() const {
            return speed_affected_;
        }
        inline bool tools_affected() const {
            return tools_affected_;
        }
        inline bool morale_affected() const {
            return morale_affected_;
        }
        inline bool verbose_tooltip() const {
            return verbose_tooltip_;
        }
        inline float rest_amount() const {
            return rest_amount_;
        }
        inline bool suppress_comfort() const {
            return suppress_comfort_lines_;
        }
        inline activity_bubble_effect bubble_effect() const {
            return bubble_effect_;
        }

        auto has_interrupts() const {
            return has_interrupts_;
        }
        auto vision_interrupts() const {
            return vision_interrupts_;
        }
        auto morale_interrupts() const {
            return morale_interrupts_;
        }
        auto total_speed_interrupts() const {
            return total_speed_interrupts_;
        }

        inline unsigned short max_assistants() const {
            return max_assistants_;
        }
        /**
         * If true, player will refuel one adjacent fire if there is firewood spot adjacent.
         */
        bool will_refuel_fires() const {
            return refuel_fires;
        }
        /**
         * If true, player will automatically consume from relevant auto-eat/drink zones during activity
         */
        bool valid_auto_needs() const {
            return auto_needs;
        }
        void call_do_turn( player_activity *, player * ) const;
        /** Returns whether it had a finish function or not */
        bool call_finish( player_activity *, player * ) const;

        ret_val<bool> check_interrupts( const Character &, const activity_speed * ) const;

        /** JSON stuff */
        static void load( const JsonObject &jo );
        static void check_consistency();
        static void reset();

        LUA_TYPE_OPS( activity_type, id_ );
};

