#pragma once

#include <optional>
#include <string>
#include <vector>

#include "generic_factory_implement.h"
#include "string_id.h"

class JsonObject;
template<typename T>
class generic_factory;

class skill_boost
{
    public:
        skill_boost() = default;

        std::string stat() const;
        const std::vector<std::string> &skills() const;
        float calc_bonus( int skill_total ) const;

        IMPLEMENT_GENERIC_FACTORY_HEADER( skill_boost, load_boost )

        static std::optional<skill_boost> get( const std::string &stat_str );

    private:
        friend class generic_factory<skill_boost>;
        string_id<skill_boost> id;
        bool was_loaded = false;
        std::vector<std::string> _skills;
        int _offset = 0;
        float _power = 0.0f;
};


