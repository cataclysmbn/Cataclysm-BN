#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>

#include "calendar.h"
#include "catalua_type_operators.h"
#include "translations.h"
#include "type_id.h"

class JsonObject;
class item;

struct mending_method {
    std::string id;
    translation name;
    translation description;
    translation success_msg;
    time_duration time;
    std::map<skill_id, int> skills;
    requirement_id requirements;
    std::optional<fault_id> turns_into;
    std::optional<fault_id> also_mends;

    /// Fault left on @p target after mending: none in place of "fault_gun_unlubricated" on a NEEDS_NO_LUBE item.
    auto fault_left_on( const item &target ) const -> std::optional<fault_id>;
};

class fault
{
    public:
        fault() : id_( fault_id::NULL_ID() ) {}

        const fault_id &id() const {
            return id_;
        }

        bool is_null() const {
            return id_ == fault_id::NULL_ID();
        }

        std::string name() const {
            return name_.translated();
        }

        std::string description() const {
            return description_.translated();
        }

        const std::map<std::string, mending_method> &mending_methods() const {
            return mending_methods_;
        }

        const mending_method *find_mending_method( const std::string &id ) const {
            if( mending_methods_.find( id ) != mending_methods_.end() ) {
                return &mending_methods_.at( id );
            } else {
                return nullptr;
            }
        }

        bool has_flag( const std::string &flag ) const {
            return flags.contains( flag );
        }

        /** Load fault from JSON definition */
        static void load_fault( const JsonObject &jo );

        /** Get all currently loaded faults */
        static const std::map<fault_id, fault> &all();

        /** Clear all loaded faults (invalidating any pointers) */
        static void reset();

        /** Checks all loaded from JSON are valid */
        static void check_consistency();

    private:
        fault_id id_;
        translation name_;
        translation description_;
        std::map<std::string, mending_method> mending_methods_;
        std::set<std::string> flags;

    public:
        LUA_TYPE_OPS( fault, id_ );
};


