#include "catch/catch.hpp"
#include "fstream_utils.h"
#include "help.h"
#include "json.h"
#include "utils/path_info.h"

#include <sstream>
#include <string>
#include <vector>

TEST_CASE("help_entries_follow_json_order", "[help]") {
    auto input = std::istringstream(R"([
        {
            "type": "help",
            "name": "<b|B>: Second",
            "messages": [ "second" ]
        },
        {
            "type": "help",
            "name": "<a|A>: First",
            "messages": [ "first" ]
        }
    ])");
    auto jsin = JsonIn(input);
    const auto entries = parse_help_entries(jsin);

    REQUIRE(entries.size() == 2);
    CHECK(entries[0].name == "<b|B>: Second");
    CHECK(entries[0].messages == std::vector<std::string>{"second"});
    CHECK(entries[0].hotkeys == std::vector<std::string>{"b", "B"});
    CHECK(entries[1].name == "<a|A>: First");
    CHECK(entries[1].messages == std::vector<std::string>{"first"});
    CHECK(entries[1].hotkeys == std::vector<std::string>{"a", "A"});
}

TEST_CASE("help_data_loads_in_file_order", "[help]") {
    std::vector<help_entry> entries;
    REQUIRE(read_from_file_json(
        PATH_INFO::help(), [&](JsonIn& jsin) { entries = parse_help_entries(jsin); }, true));

    std::vector<std::string> file_names;
    REQUIRE(read_from_file_json(
        PATH_INFO::help(),
        [&](JsonIn& jsin) {
            jsin.start_array();
            while (!jsin.end_array()) {
                auto jo = jsin.get_object();
                jo.allow_omitted_members();
                file_names.push_back(jo.get_string("name"));
            }
        },
        true));

    REQUIRE(entries.size() == file_names.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        CHECK(entries[i].name == file_names[i]);
        CHECK_FALSE(entries[i].messages.empty());
        CHECK_FALSE(entries[i].hotkeys.empty());
    }
}
