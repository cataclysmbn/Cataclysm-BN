#pragma once

#include "type_id.h"

#include <string>
#include <vector>

class JsonObject;


class ascii_art {
public:
    void load(const JsonObject& jo, const std::string&);
    bool was_loaded = false;

    ascii_art_id id;
    std::vector<std::string> picture;
};
