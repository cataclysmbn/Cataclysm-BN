#include "utils/json_source_location.h"

#include "debug.h"
#include "init.h"

void throw_error_at_json_loc(const json_source_location& loc, const std::string& message) {
    if (!loc.path) { throw JsonError(string_format("Json error: (unknown pos): %s", message)); }
    auto jsin = JsonIn(find_json_dom(*loc.path), loc);
    jsin.error(message);
}

void show_warning_at_json_loc(const json_source_location& loc, const std::string& message) {
    try {
        throw_error_at_json_loc(loc, message);
    } catch (const JsonError& err) { debugmsg("%s", err.what()); }
}
