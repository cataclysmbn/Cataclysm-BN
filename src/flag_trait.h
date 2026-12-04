#pragma once

#include <set>
#include <string>

#include "catalua_type_operators.h"
#include "generic_factory_implement.h"
#include "type_id.h"

class JsonObject;

class json_trait_flag
{
        friend class DynamicDataLoader;
        friend class generic_factory<json_trait_flag>;

    public:
        // used by generic_factory
        trait_flag_str_id id = trait_flag_str_id::NULL_ID();
        bool was_loaded = false;

        json_trait_flag() = default;

        /** Fetches flag definition (or null flag if not found) */
        static const json_trait_flag &get( const std::string &id );

        /** Is this a valid (non-null) flag */
        operator bool() const;

        /** true, if flags were loaded */
        static bool is_ready();

        LUA_TYPE_OPS( json_trait_flag, id );
        IMPLEMENT_GENERIC_FACTORY_HEADER( json_trait_flag, load_all )

    private:
        std::set<trait_flag_str_id> conflicts_;

};


