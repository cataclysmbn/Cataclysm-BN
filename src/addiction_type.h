#pragma once

#include "calendar.h"
#include "catalua_type_operators.h"
#include "enum_traits.h"
#include "translations.h"
#include "type_id.h"

#include <string>

class JsonObject;

// Legacy identifier for the hardcoded addiction types. JSON-defined
// addiction types may reference one for save and event compatibility.
enum class add_type : int {
    NONE,
    CAFFEINE, ALCOHOL, SLEEP, PKILLER, SPEED, CIG,
    COKE, CRACK, MUTAGEN, DIAZEPAM,
    MARLOSS_R, MARLOSS_B, MARLOSS_Y,
    NUM_ADD_TYPES // last
};

template<>
struct enum_traits<add_type> {
    static constexpr add_type last = add_type::NUM_ADD_TYPES;
};

class addiction_type_data
{
    public:
        addiction_type_id id;
        bool was_loaded = false;

        // Display name; finishes the sentence "Became addicted to ____".
        translation name;
        // Name of the withdrawal effect in the status UI (e.g. "Nicotine
        // Withdrawal"); falls back to `name` when omitted.
        translation withdrawal_name;
        // Long description shown in the character status UI.
        translation description;
        // Morale type applied for cravings; null when the type causes none.
        morale_type craving_morale;
        // Legacy enum alias used for old save files and the hardcoded
        // withdrawal behavior.
        add_type legacy_enum = add_type::NONE;
        // Optional Lua callback ("lua:NAME") that replaces the hardcoded
        // withdrawal behavior while suffering from this addiction.
        std::string on_withdrawal;
        // How long a single dose keeps the addiction sated before withdrawal
        // sets in; the hardcoded default matches the legacy behavior.
        time_duration sated_time = 2_hours;
        // Minimum time between withdrawal ticks while suffering from this
        // addiction; 0 ticks every turn (the legacy behavior).
        time_duration withdrawal_interval = 0_turns;

        static void load_type( const JsonObject &jo, const std::string &src );
        static void check_all();
        static void reset();

        void load( const JsonObject &jo, const std::string &src );
        void check() const;

        LUA_TYPE_OPS( addiction_type_data, id );
};
