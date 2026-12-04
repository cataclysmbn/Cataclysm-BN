#include "game/ascii_art.h"

#include "ui/output.h"
#include "utils/assign.h"
#include "utils/catacharset.h"
#include "utils/debug.h"
#include "utils/generic_factory.h"
#include "utils/string_id.h"
#include "utils/type_id_implement.h"

#include <set>

static const int ascii_art_width = 42;

namespace {
generic_factory<ascii_art> ascii_art_factory("ascii_art");
} // namespace

IMPLEMENT_STRING_AND_INT_IDS(ascii_art, ascii_art_factory);

void ascii_art::reset() { ascii_art_factory.reset(); }

void ascii_art::load_ascii_art(const JsonObject& jo, const std::string& src) {
    ascii_art_factory.load(jo, src);
}

void ascii_art::load(const JsonObject& jo, const std::string&) {
    assign(jo, "id", id);

    assign(jo, "picture", picture);
    for (std::string& line : picture) {
        if (utf8_width(remove_color_tags(line)) > ascii_art_width) {
            line = trim_by_length(line, ascii_art_width);
            debugmsg("picture in %s contains a line too long to be displayed (>%i char).",
                     id.c_str(), ascii_art_width);
        }
    }
}
