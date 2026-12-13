#pragma once

#include "calendar.h"

class distribution_grid;
class recipe;

namespace data_vars {
class data_set;
} // namespace data_vars

namespace multicooker {

/// Duration and grid energy of one furniture multicooker job.
struct job_cost {
    time_duration duration = 0_turns;
    int charges = 0;
};

/// Calculates the cost of @p batch batches of @p rec from the variables of the furniture.
auto calculate_job_cost(const data_vars::data_set& vars, const recipe& rec, int batch) -> job_cost;

/// Takes the energy for the full job from @p grid and stores the job in @p vars.
/// Does nothing and returns false if the grid does not have enough energy.
auto start_job(data_vars::data_set& vars, distribution_grid& grid, const recipe& rec, int batch)
    -> bool;

/// Removes the job from @p vars. Refunds to @p grid the energy paid at the start for the
/// minutes left.
auto end_job(data_vars::data_set& vars, distribution_grid& grid) -> void;

} // namespace multicooker
