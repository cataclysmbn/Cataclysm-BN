#pragma once

#include <string>
#include <vector>

#include "generic_factory_implement.h"
#include "type_id.h"

class JsonObject;


class ascii_art
{
    public:
        IMPLEMENT_GENERIC_FACTORY_HEADER( ascii_art, load_ascii_art )
        bool was_loaded = false;

        ascii_art_id id;
        std::vector<std::string> picture;
};


