#pragma once

#include <string>

#include "coordinates.h"

class JsonObject;
class player;
class map;
class Character;

namespace gates
{

/** opens/closes the gate via player's activity */
void toggle_gate( const tripoint_bub_ms &pos, Character &who );
/** opens/closes the gate immediately */
void toggle_gate( const tripoint_bub_ms &pos );

} // namespace gates

namespace doors
{

/**
 * Handles deducting moves, printing messages (only non-NPCs cause messages), actually closing it,
 * checking if it can be closed, etc.
*/
void close_door( map &m, Character &who, const tripoint_bub_ms &closep );

/// Opens each row of locked metal doors that reaches within 3 tiles of @p center; true if any opened.
auto open_locked_door_rows( map &m, const tripoint_bub_ms &center ) -> bool;

} // namespace doors


