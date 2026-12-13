#include "craft/multicooker_job.h"

#include "data_vars.h"
#include "distribution_grid.h"
#include "recipe.h"

#include <cmath>

namespace multicooker {

auto calculate_job_cost(const data_vars::data_set& vars, const recipe& rec, const int batch)
    -> job_cost {
    const auto moves = rec.batch_time(batch, 1.0f, 0) * vars.get("CRAFTSPEEDMULT", 1.0);
    const auto duration = time_duration::from_turns(
        static_cast<int>(moves / to_moves<int>(1_turns)));
    const auto energy =
        vars.get("CHARGE_START", 0.0)
        + to_turns<double>(duration) / to_turns<double>(1_minutes) * vars.get("CHARGE_PER_MIN", 0.0);
    return {.duration = duration, .charges = static_cast<int>(std::ceil(energy))};
}

auto start_job(
    data_vars::data_set& vars, distribution_grid& grid, const recipe& rec, const int batch)
    -> bool {
    const auto cost = calculate_job_cost(vars, rec, batch);
    if (grid.get_resource() < cost.charges) { return false; }
    grid.mod_resource(-cost.charges);

    vars.set("ACTIVE", true);
    vars.set("RECIPE", rec.ident().str());
    vars.set("RESULT", rec.result().str());
    vars.set("STARTTIME", to_turn<int>(calendar::turn));
    vars.set("COOKTIME", to_turns<int>(cost.duration));
    vars.set("BATCHCOUNT", rec.makes_amount() * batch);
    vars.set("PAID_PER_MIN", vars.get("CHARGE_PER_MIN", 0.0));
    return true;
}

auto end_job(data_vars::data_set& vars, distribution_grid& grid) -> void {
    const auto left =
        vars.get("STARTTIME", 0) + vars.get("COOKTIME", 0) - to_turn<int>(calendar::turn);
    if (left > 0) {
        grid.mod_resource(
            static_cast<int>(left / to_turns<double>(1_minutes) * vars.get("PAID_PER_MIN", 0.0)));
    }
    for (const auto* key :
         {"RESULT", "ACTIVE", "STARTTIME", "COOKTIME", "BATCHCOUNT", "RECIPE", "PAID_PER_MIN"}) {
        vars.erase(key);
    }
}

} // namespace multicooker
