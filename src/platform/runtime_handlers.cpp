#include "platform/runtime_handlers.h"

#include "game/game.h"
#include "game/init.h"
#include "platform/cursesdef.h"
#include "utils/debug.h"

[[noreturn]]
void exit_handler(int status) {
    DynamicDataLoader::get_instance().unload_data();
    deinitDebug();
    g.reset();
    catacurses::endwin();
    exit(status);
}
