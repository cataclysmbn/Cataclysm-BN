#pragma once

#include <string>
#include <vector>

#include "generic_factory_implement.h"
#include "translations.h"
#include "type_id.h"

class JsonObject;

struct construction_group {
        IMPLEMENT_GENERIC_FACTORY_HEADER( construction_group, load_construction_groups )

        construction_group_str_id id;
        bool was_loaded = false;

        std::string name() const;

        static size_t count();

    private:
        translation _name;
};

