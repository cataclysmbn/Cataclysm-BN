#pragma once

#include <string>

struct attack_statblock;

/// Gets the translated name of a weapon attack, such as "Thrust".
///
/// The name from JSON has priority. If there is none, common attack IDs have a default name.
/// Other attacks show their ID, so that mod authors see that the attack needs a name in JSON.
/// Empty for the "DEFAULT" attack, because the game makes it and no author can name it.
auto attack_name(const std::string& attack_id, const attack_statblock& attack) -> std::string;
