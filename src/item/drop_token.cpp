#include "item/drop_token.h"

#include "game/calendar.h"
#include "game/game.h"
#include "utils/json.h"

void item_drop_token::serialize(JsonOut& jsout) const {
    jsout.start_object();

    jsout.member("turn", turn);
    jsout.member("drop_number", drop_number);
    jsout.member("parent_number", parent_number);

    jsout.end_object();
}

void item_drop_token::deserialize(JsonIn& jsin) {
    JsonObject jo = jsin.get_object();
    jo.read("turn", turn);
    jo.read("drop_number", drop_number);
    jo.read("parent_number", parent_number);
}

auto drop_token_provider::make_next(time_point turn) -> item_drop_token {
    if (turn != last_turn) {
        last_turn = turn;
        last_drop = 0;
    }

    last_drop++;

    return item_drop_token{turn, last_drop, last_drop};
}

void drop_token_provider::clear() {
    last_turn = calendar::before_time_starts;
    last_drop = 0;
}

void drop_token_provider::serialize(JsonOut& jsout) const {
    jsout.start_object();

    jsout.member("last_turn", last_turn);
    jsout.member("last_drop", last_drop);

    jsout.end_object();
}

void drop_token_provider::deserialize(JsonIn& jsin) {
    JsonObject jo = jsin.get_object();
    jo.read("last_turn", last_turn);
    jo.read("last_drop", last_drop);
}

namespace drop_token {

auto get_provider() -> drop_token_provider& { return *g->token_provider_ptr; }

} // namespace drop_token

auto operator<<(std::ostream& os, const item_drop_token& dt) -> std::ostream& {
    os << "{turn:" << to_turn<int>(dt.turn) << ", drop:" << dt.drop_number
       << ", parent:" << dt.parent_number << '}';
    return os;
}
