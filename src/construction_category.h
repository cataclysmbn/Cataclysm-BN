#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "generic_factory_implement.h"
#include "type_id.h"
#include "translations.h"

class JsonObject;

struct construction_category {
        IMPLEMENT_GENERIC_FACTORY_HEADER( construction_category, load_all )

        construction_category_id id;
        bool was_loaded = false;

        std::string name() const {
            return _name.translated();
        }
        static size_t count();

    private:
        translation _name;
};

