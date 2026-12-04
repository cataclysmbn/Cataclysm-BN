#pragma once

#include "android_ui/action_bar_model.h"

namespace action_bar
{

/// Loads the player's customisation from <config dir>/action_bar.json.
/// A missing or unreadable file yields default_config(); the result is always normalized.
auto load_config() -> config;

/// Writes the customisation to <config dir>/action_bar.json. Returns false on failure.
auto save_config( const config &cfg ) -> bool;

} // namespace action_bar
