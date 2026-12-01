#pragma once

class submap;

/// Replaces saved active furniture data whose type differs from its furniture definition.
/// This lets a change of a furniture's `active` type in JSON (for example wind turbines
/// from `steady_consumer` to `wind`) reach furniture that is already in a save.
/// The time of the last update is kept, so no energy is made or lost twice.
auto migrate_active_furniture_types(submap& sm) -> void;
