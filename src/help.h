#pragma once

#include <string>
#include <vector>

#include "cursesdef.h"
#include "input.h"

class JsonIn;

struct help_entry {
    std::string name;
    std::vector<std::string> messages;
    std::vector<std::string> hotkeys;
};

auto parse_help_entries( JsonIn &jsin ) -> std::vector<help_entry>;

class help
{
    public:
        void load();
        void display_help();

    private:
        void deserialize( JsonIn &jsin );
        void draw_menu( const catacurses::window &win );

        std::vector<help_entry> help_texts;

        input_context ctxt;
};

help &get_help();

std::string get_hint();


