#include "weather.h"

#include "../overmap/overmap.h"
#include "../overmap/overmapbuffer.h"
#include "action_time_scale.h"
#include "activity_time_cadence.h"
#include "avatar.h"
#include "calendar.h"
#include "cata_cartesian_product.h"
#include "cata_utility.h"
#include "catalua_hooks.h"
#include "catalua_sol.h"
#include "coordinates.h"
#include "dimension_info.h"
#include "enums.h"
#include "game.h"
#include "game/bodypart.h"
#include "game/world_type.h"
#include "game_constants.h"
#include "item.h"
#include "item_contents.h"
#include "map/map.h"
#include "map/mapbuffer.h"
#include "map/submap.h"
#include "math/point.h"
#include "math_defines.h"
#include "messages.h"
#include "options.h"
#include "point_float.h"
#include "profile.h"
#include "regional_settings.h"
#include "rng.h"
#include "sounds.h"
#include "translations.h"
#include "trap.h"
#include "type_id.h"
#include "units.h"
#include "units_temperature.h"
#include "utils/assign.h"
#include "utils/string_formatter.h"
#include "vehicle/vpart_position.h"
#include "weather_gen.h"
#include "wind_power.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <ranges>
#include <string>
#include <vector>

static const activity_id ACT_WAIT_WEATHER("ACT_WAIT_WEATHER");

static const bionic_id bio_sunglasses("bio_sunglasses");

static const efftype_id effect_glare("glare");
static const efftype_id effect_sleep("sleep");
static const efftype_id effect_snow_glare("snow_glare");

static const itype_id itype_water("water");
static const itype_id itype_water_acid("water_acid");
static const itype_id itype_water_acid_weak("water_acid_weak");

static const trait_id trait_CEPH_VISION("CEPH_VISION");
static const trait_id trait_FEATHERS("FEATHERS");

static const flag_id json_flag_RAIN_PROTECT("RAIN_PROTECT");
static const flag_id json_flag_RAINPROOF("RAINPROOF");
static const flag_id json_flag_SUN_GLASSES("SUN_GLASSES");

static const enchantment_flag_id ench_flag_ANTIGLARE("ANTIGLARE");

/**
 * \defgroup Weather "Weather and its implications."
 * @{
 */

auto get_weather() -> weather_manager& { return *g->weather_manager_ptr; }

static auto is_player_outside() -> bool {
    if (g->get_levz() < 0) { return false; }
    const tripoint_bub_ms& pos = get_player_character().bub_pos();
    if (!get_map().is_outside(pos)) { return false; }
    const optional_vpart_position vp = get_map().veh_at(pos);
    return !vp || !vp->is_inside();
}

void glare(const weather_type_id& w) {
    // General prepequisites for glare
    if (!is_player_outside() || !g->is_in_sunlight(g->u.bub_pos()) || g->u.in_sleep_state()
        || g->u.worn_with_flag(json_flag_SUN_GLASSES) || g->u.has_bionic(bio_sunglasses)
        || g->u.has_enchantment_flag(ench_flag_ANTIGLARE) || g->u.is_blind()) {
        return;
    }

    time_duration dur = 0_turns;
    const efftype_id* effect = nullptr;
    season_type season = season_of_year(calendar::turn);
    if (season == WINTER) {
        // Winter snow glare: for both clear & sunny weather
        effect = &effect_snow_glare;
        dur = g->u.has_effect(*effect) ? 1_turns : 2_turns;
    } else if (w->sun_intensity == sun_intensity_type::high) {
        // Sun glare: only for bright sunny weather
        effect = &effect_glare;
        dur = g->u.has_effect(*effect) ? 1_turns : 2_turns;
    }
    // apply final glare effect
    if (dur > 0_turns && effect != nullptr) {
        // enhance/reduce by some traits
        if (g->u.has_trait(trait_CEPH_VISION)) { dur = dur * 2; }
        g->u.add_effect(*effect, dur);
    }
}

auto incident_sunlight(const weather_type_id& wtype, const time_point& t) -> int {
    return std::max<float>(0.0f, sunlight(t, false) + wtype->light_modifier);
}

inline void proc_weather_sum(
    const weather_type_id wtype, weather_sum& data, const time_point& t,
    const time_duration& tick_size) {
    int amount = 0;
    if (wtype->rains) {
        switch (wtype->precip) {
            case precip_class::very_light:
                amount = 1 * to_turns<int>(tick_size);
                break;
            case precip_class::light:
                amount = 4 * to_turns<int>(tick_size);
                break;
            case precip_class::medium:
                amount = 6 * to_turns<int>(tick_size);
                break;
            case precip_class::heavy:
                amount = 8 * to_turns<int>(tick_size);
                break;
            default:
                break;
        }
    }
    if (wtype->acidic) {
        data.acid_amount += amount;
    } else {
        data.rain_amount += amount;
    }


    // TODO: Change this sunlight "sampling" here into a proper interpolation
    const float tick_sunlight = incident_sunlight(wtype, t);
    data.sunlight += tick_sunlight * to_turns<int>(tick_size);
}

auto current_weather(const tripoint_abs_ms& location, const time_point& t)
    -> const weather_type_id& {
    const weather_manager& weather = get_weather();
    const auto wgen = weather.get_cur_weather_gen();
    if (const weather_type_id* omt_override =
            weather.get_omt_weather_override(project_to<coords::omt>(location), t)) {
        return *omt_override;
    }
    if (weather.weather_override) { return weather.weather_override; }
    return wgen.get_weather_conditions(location, t, g->get_seed());
}

auto sum_conditions(const time_point& start, const time_point& end, const tripoint_abs_ms& location)
    -> weather_sum {
    time_duration tick_size = 0_turns;
    weather_sum data;

    for (time_point t = start; t < end; t += tick_size) {
        const time_duration diff = end - t;
        if (diff < 10_turns) {
            tick_size = 1_turns;
        } else if (diff > 7_days) {
            tick_size = 1_hours;
        } else {
            tick_size = 1_minutes;
        }

        weather_type_id wtype = current_weather(location, t);
        proc_weather_sum(wtype, data, t, tick_size);
        const weather_manager& weather = get_weather();
        data.wind_amount +=
            std::lround(units::to_kmh(get_local_windpower({
                .windpower = weather.windspeed,
                // TODO: fix point types
                .omter = get_overmapbuffer(get_avatar().get_dimension())
                             .ter(tripoint_abs_omt(project_to<coords::omt>(location))),
                .location = location,
                .winddirection = weather.winddirection,
            })))
            * to_turns<int>(tick_size);
    }
    return data;
}

/**
 * Determine what a funnel has filled out of game, using funnelcontainer.bday as a starting point.
 */
void retroactively_fill_from_funnel(
    item& it, const trap& tr, const time_point& start, const time_point& end,
    const tripoint_abs_ms& pos) {
    if (start > end || !tr.is_funnel()) { return; }

    // bday == last fill check
    it.set_birthday(end);
    weather_sum data = sum_conditions(start, end, pos);

    // Technically 0.0 division is OK, but it will be cleaner without it
    if (data.rain_amount > 0) {
        const int rain = roll_remainder(1.0 / tr.funnel_turns_per_charge(data.rain_amount));
        it.add_rain_to_container(false, rain);
        // add_msg(m_debug, "Retroactively adding %d water from turn %d to %d", rain, startturn,
        // endturn);
    }

    if (data.acid_amount > 0) {
        const int acid = roll_remainder(1.0 / tr.funnel_turns_per_charge(data.acid_amount));
        it.add_rain_to_container(true, acid);
    }
}

/**
 * Add charge(s) of rain to given container, possibly contaminating it.
 */
void item::add_rain_to_container(bool acid, int charges) {
    if (charges <= 0) { return; }
    detached_ptr<item> ret = item::spawn(acid ? itype_water_acid : itype_water, calendar::turn);
    const int capa = get_remaining_capacity_for_liquid(*ret, true);
    if (contents.empty()) {
        // This is easy. Just add 1 charge of the rain liquid to the container.
        if (!acid) {
            // Funnels aren't always clean enough for water. // TODO: disinfectant squeegie->funnel
            ret->poison = one_in(10) ? 1 : 0;
        }
        ret->charges = std::min(charges, capa);
        put_in(std::move(ret));
    } else {
        // The container already has a liquid.
        item& liq = contents.front();
        int orig = liq.charges;
        int added = std::min(charges, capa);
        if (capa > 0) { liq.charges += added; }

        if (liq.typeId() == ret->typeId() || liq.typeId() == itype_water_acid_weak) {
            // The container already contains this liquid or weakly acidic water.
            // Don't do anything special -- we already added liquid.
        } else {
            // The rain is different from what's in the container.
            // Turn the container's liquid into weak acid with a probability
            // based on its current volume.

            // If it's raining acid and this container started with 7
            // charges of water, the liquid will now be 1/8th acid or,
            // equivalently, 1/4th weak acid (the rest being water). A
            // stochastic approach gives the liquid a 1 in 4 (or 2 in
            // liquid.charges) chance of becoming weak acid.
            const bool transmute = x_in_y(2 * added, liq.charges);

            if (transmute) {
                contents.front().convert(itype_water_acid_weak);
            } else if (liq.typeId() == itype_water) {
                // The container has water, and the acid rain didn't turn it
                // into weak acid. Poison the water instead, assuming 1
                // charge of acid would act like a charge of water with poison 5.
                int total_poison = liq.poison * orig + 5 * added;
                liq.poison = total_poison / liq.charges;
                int leftover_poison = total_poison - liq.poison * liq.charges;
                if (leftover_poison > rng(0, liq.charges)) { liq.poison++; }
            }
        }
    }
}

auto funnel_charges_per_turn(const double surface_area_mm2, const double rain_depth_mm_per_hour)
    -> double {
    // 1mm rain on 1m^2 == 1 liter water == 1000ml
    // 1 liter == 4 volume
    // 1 volume == 250ml: containers
    // 1 volume == 200ml: water
    // How many charges of water can we collect in a turn (usually <1.0)?
    if (rain_depth_mm_per_hour == 0.0) { return 0.0; }

    // Calculate once, because that part is expensive
    // FIXME: make non-static
    // TODO!: yeah... push up
    item& water = *item::spawn_temporary(itype_water, calendar::start_of_cataclysm);
    // 250ml
    static const double charge_ml = static_cast<double>(to_gram(water.weight())) / water.charges;

    const double vol_mm3_per_hour = surface_area_mm2 * rain_depth_mm_per_hour;
    const double vol_mm3_per_turn = vol_mm3_per_hour / to_turns<int>(1_hours);

    const double ml_to_mm3 = 1000;
    const double charges_per_turn = vol_mm3_per_turn / (charge_ml * ml_to_mm3);

    return charges_per_turn;
}

static auto trap_funnel_turns_per_charge(double rain_depth_mm_per_hour, int funnel_radius_mm)
    -> double {
    // 1mm rain on 1m^2 == 1 liter water == 1000ml
    // 1 liter == 4 volume
    // 1 volume == 250ml: containers
    // 1 volume == 200ml: water
    // How many turns should it take for us to collect 1 charge of rainwater?
    // "..."
    if (rain_depth_mm_per_hour == 0.0) { return 0.0; }

    const double surface_area_mm2 = M_PI * (funnel_radius_mm * funnel_radius_mm);
    const double charges_per_turn =
        funnel_charges_per_turn(surface_area_mm2, rain_depth_mm_per_hour);

    if (charges_per_turn > 0.0) { return 1.0 / charges_per_turn; }

    return 0.0;
}

auto trap::funnel_turns_per_charge(double rain_depth_mm_per_hour) const -> double {
    return trap_funnel_turns_per_charge(rain_depth_mm_per_hour, funnel_radius_mm);
}

/**
 * Terrain-trap and Map-trap funnel caches.
 */
std::vector<std::pair<ter_id, int>> terrain_funnel_cache;
std::vector<std::pair<trap_id, int>> trap_funnel_cache;

/**
 * Generates a 144-bit scan using ter_id and trap_id funnel caches
 */
static std::array<uint64_t, 3> scan_submap_funnels(
    std::span<const ter_id, 144> terrain, std::span<const trap_id, 144> traps) {
    std::array<uint64_t, 3> mask = {0, 0, 0};

    constexpr size_t offsets[3] = {0, 64, 128}; // 0..63, 64..127, 128..143
    constexpr size_t counts[3] = {64, 64, 16};

    for (size_t w = 0; w < 3; ++w) {
        uint64_t wmask = 0;
        const size_t base = offsets[w];
        const size_t len = counts[w];

        for (size_t bit = 0; bit < len; ++bit) {
            const size_t idx = base + bit;
            const auto t_id = terrain[idx];
            const auto tr_id = traps[idx];

            bool hit = false;
            for (const auto& v : terrain_funnel_cache) { hit |= (v.first == t_id); }
            for (const auto& v : trap_funnel_cache) { hit |= (v.first == tr_id); }

            wmask |= (uint64_t{hit} << bit);
        }
        mask[w] = wmask;
    }
    return mask;
}

/**
 * Main routine for filling funnels from weather effects.
 */
/**
 * Fill funnels and makeshift funnels from weather effects.
 * Iterates map::funnel_locations_ — a persistent list of known funnel-containing submaps —
 * so no mapbuffer scan is required. Covers funnels at player bases and other
 * loaded-but-out-of-bubble locations.
 * Removes submap locations if they no longer contain a funnel.
 */
static void fill_water_collectors(int mmPerHour, bool acid) {
    ZoneScopedN("fill_water_collectors");
    auto& mbuf = MAPBUFFER_REGISTRY.get(g->m.get_bound_dimension());
    std::erase_if(g->m.get_funnel_locations(), [&](const tripoint_abs_sm sm_location) -> bool {
        auto* sm = mbuf.lookup_submap_in_memory(sm_location);
        if (!sm) { return true; } // Remove unloaded submaps
        // scan terrain and trap spans for funnels

        auto ter_view = sm->get_ter_view();
        auto trap_view = sm->get_trap_view();
        auto funnel_mask = scan_submap_funnels(ter_view, trap_view);

        if ((funnel_mask[0] | funnel_mask[1] | funnel_mask[2]) == 0) { return true; }

        // We've gotten here so now we have to process each tile with a [terrain] trap on it!
        // We have at least one so no matter what happens we're going to keep the chunk
        for (size_t w = 0; w < 3; ++w) {
            uint64_t funnels = funnel_mask[w];
            while (funnels != 0) {
                const size_t bit = std::countr_zero(funnels);
                const size_t tile_idx = w * 64 + bit;
                const int lx = static_cast<int>(tile_idx / 12);
                const int ly = static_cast<int>(tile_idx % 12);
                const point_sm_ms lp(lx, ly);
                funnels &= (funnels - 1); // Clear lowest set bit

                // Process the single tile
                // 1. Figure out funnel's radius
                const auto ter = ter_view[tile_idx];
                const auto tr = trap_view[tile_idx];
                int funnel_radius_mm = 0;
                for (const auto& t : terrain_funnel_cache) {
                    funnel_radius_mm += (t.first == ter) * t.second;
                }
                for (const auto& t : trap_funnel_cache) {
                    funnel_radius_mm += (t.first == tr) * t.second;
                }

                if (funnel_radius_mm == 0) {
                    continue;
                } // paranoia check: for some reason this one did not have a valid funnel?
                if (!one_in(trap_funnel_turns_per_charge(mmPerHour, funnel_radius_mm))) {
                    continue;
                }
                const auto loc = project_combine(sm_location, lp);
                // Put the rain in the largest container here which is either empty or
                // contains some mixture of impure water and acid.
                units::volume maxcontains = 0_ml;
                map_stack items = g->m.i_at(abs_to_bub(loc));
                auto container = items.end();
                for (auto candidate = items.begin(); candidate != items.end(); ++candidate) {
                    if ((*candidate)->is_funnel_container(maxcontains)) { container = candidate; }
                }
                if (container != items.end()) {
                    (*container)->add_rain_to_container(acid, 1);
                    (*container)->set_age(0_turns);
                }
            }
        }

        return false;
    });
}

/**
 * Main routine for wet effects caused by weather.
 * Drenching the player is applied after checks against worn and held items.
 *
 * The warmth of armor is considered when determining how much drench happens per tick.
 *
 * Note that this is not the only place where drenching can happen.
 * For example, moving or swimming into water tiles will also cause drenching.
 * @see fill_water_collectors
 * @see map::decay_fields_and_scent
 * @see player::drench
 */
void weather_effect::wet_player(int amount) {
    ZoneScopedN("wet_player");
    Character& target = get_avatar();
    if (!is_player_outside() || target.has_trait(trait_FEATHERS)
        || target.primary_weapon().has_flag(json_flag_RAIN_PROTECT)
        || (!one_in(50) && target.worn_with_flag(json_flag_RAINPROOF))) {
        return;
    }
    // Coarse correction to get us back to previously intended soaking rate.
    if (!action_time_scale::once_every_this_tick(6_seconds)) { return; }
    std::map<bodypart_id, std::vector<const item*>> clothing_map;
    const auto& all_bps = target.get_all_body_parts();
    for (const bodypart_id& bp : all_bps) { clothing_map.emplace(bp, std::vector<const item*>()); }
    for (const item* const& it : target.worn) {
        // TODO: Port body part set id changes
        const body_part_set& covered = it->get_covered_body_parts();
        for (const bodypart_id& bp : all_bps) {
            if (covered.test(bp.id())) { clothing_map[bp.id()].emplace_back(it); }
        }
    }
    std::map<bodypart_id, int> warmth_bp = target.warmth(clothing_map);
    const int warmth_delay = warmth_bp[body_part_torso] * 0.8 + warmth_bp[body_part_head] * 0.2;
    if (rng(0, 100 - amount + warmth_delay) > 10) {
        // Thick clothing slows down (but doesn't cap) soaking
        return;
    }

    const bodypart& torso = target.get_part(body_part_torso);
    body_part_set drenched_parts{
        {bodypart_str_id("torso"), bodypart_str_id("arm_l"), bodypart_str_id("arm_r"),
         bodypart_str_id("head")}};
    if (torso.get_wetness() * 100 >= torso.get_drench_capacity() * 50) {
        // Once upper body is 50%+ drenched, start soaking the legs too
        drenched_parts.unify_set({{bodypart_str_id("leg_l"), bodypart_str_id("leg_r")}});
    }

    g->u.drench(amount, drenched_parts, false);
}

/**
 * Thunder.
 * Flavor messages. Very wet.
 */
void weather_effect::thunder(int intensity) {
    if (!g->u.has_effect(effect_sleep) && !g->u.is_deaf() && one_in(intensity)) {
        if (g->get_levz() >= 0) {
            add_msg(_("You hear a distant rumble of thunder."));
            sfx::play_variant_sound("environment", "thunder_far", 80, random_direction());
        } else if (
            one_in(std::max(
                roll_remainder(2.0f * g->get_levz() / g->u.mutation_value("hearing_modifier")),
                1))) {
            add_msg(_("You hear a rumble of thunder from above."));
            sfx::play_variant_sound(
                "environment", "thunder_far", (80 * g->u.mutation_value("hearing_modifier")),
                random_direction());
        }
    }
}

/**
 * Lightning.
 * Chance of lightning illumination for the current turn when aboveground. Thunder.
 *
 * This used to manifest actual lightning on the map, causing fires and such, but since such effects
 * only manifest properly near the player due to the "reality bubble", this was causing undesired
 * metagame tactics such as players leaving their shelter for a more "expendable" area during
 * lightning storms.
 */
void weather_effect::lightning(int intensity) {
    if (one_in(intensity)) {
        if (g->get_levz() >= 0) {
            add_msg(_("A flash of lightning illuminates your surroundings!"));
            sfx::play_variant_sound("environment", "thunder_near", 100, random_direction());
            get_weather().lightning_active = true;
        }
    } else {
        get_weather().lightning_active = false;
    }
}

/**
 * Morale.
 * Causes the player to feel a morale effect.
 */
void weather_effect::morale(
    int intensity, int bonus, int bonus_max, time_duration duration, time_duration decay_start,
    const std::string& morale_id_str, const std::string& morale_msg, int morale_msg_frequency,
    game_message_type message_type) {
    if (!(action_time_scale::once_every_this_tick(time_duration::from_seconds(intensity))
          && is_player_outside())) {
        return;
    }

    static const morale_type morale_id(morale_id_str);
    if (!morale_id.is_valid()) {
        debugmsg("Invalid morale ID: %s", morale_id_str.c_str());
        return;
    }

    get_avatar().add_morale(morale_id, bonus, bonus_max, duration, decay_start, true);
    if (one_in(morale_msg_frequency)) { add_msg(message_type, _(morale_msg)); }
}

/**
 * Effect.
 * Causes the player to feel a status effect.
 */
void weather_effect::effect(
    int intensity, time_duration duration, bodypart_str_id bp_id, int effect_intensity,
    const std::string& effect_id_str, const std::string& effect_msg, int effect_msg_frequency,
    int effect_msg_blocked_frequency, game_message_type message_type,
    std::string precipitation_name, std::vector<std::tuple<std::string, int>> protection_data) {
    if (!(action_time_scale::once_every_this_tick(time_duration::from_seconds(intensity))
          && is_player_outside())) {
        return;
    }

    for (auto data : protection_data) {
        const std::string trait_or_flag = std::get<0>(data);
        const int odds = std::get<1>(data);
        std::string name;

        if (trait_or_flag == "DEFAULT") {
            // Special case: if the check string is equal to "DEFAULT"
            //  we dont check for any protection items
            name = "clothing";
        } else {
            const trait_id trait_id(trait_or_flag);
            const flag_id flag_id(trait_or_flag);

            bool valid_trait = trait_id.is_valid();
            bool valid_flag = flag_id.is_valid();

            if (!valid_trait && !valid_flag) {
                debugmsg("Invalid trait or flag ID: %s", trait_or_flag.c_str());
                return;
            }

            auto& you = get_avatar();
            auto held = you.primary_weapon();

            // Checking if a player has any applicable protection items
            // and resolving the name of that item if true
            if (valid_flag && you.item_worn_with_flag(flag_id) != nullptr) {
                name = you.item_worn_with_flag(flag_id)->tname();
            } else if (valid_flag && held.has_flag(flag_id)) {
                name = held.tname();
            } else if (valid_trait && you.has_trait(trait_id)) {
                name = trait_id->name();
            } else {
                // Player lacks protection items, move to next entry
                continue;
            }
        }

        if (one_in(odds)) {
            if (one_in(effect_msg_blocked_frequency)) {
                add_msg(_("Your %s protects you from the %s."), name, precipitation_name);
            }
            return;
        }
    }

    const efftype_id effect_id(effect_id_str);
    if (!effect_id.is_valid()) {
        debugmsg("Invalid effect ID: %s", effect_id_str.c_str());
        return;
    }

    get_avatar().add_effect(effect_id, duration, bp_id, effect_intensity, false, false);

    if (one_in(effect_msg_frequency)) { add_msg(message_type, _(effect_msg)); }
}

auto precip_mm_per_hour(precip_class const p) -> double
// Precipitation rate expressed as the rainfall equivalent if all
// the precipitation were rain (rather than snow).
{
    return p == precip_class::very_light ? 0.5
         : p == precip_class::light      ? 1
         : p == precip_class::medium     ? 2
         : p == precip_class::heavy
             ? 4
             : 0;
}

void handle_bulk_weather_field_decay(const weather_type_id& w, int turns) {
    ZoneScoped;
    if (w->rains && w->precip != precip_class::none) {
        fill_water_collectors(precip_mm_per_hour(w->precip), w->acidic);
        time_duration decay_time = 60_turns;
        if (w->precip == precip_class::very_light) {
            decay_time = 5_turns;
        } else if (w->precip == precip_class::light) {
            decay_time = 15_turns;
        } else if (w->precip == precip_class::medium) {
            decay_time = 30_turns;
        } else if (w->precip == precip_class::heavy) {
            decay_time = 45_turns;
        }
        g->m.decay_fields_and_scent(decay_time * turns);
    }
}
void handle_weather_effects(const weather_type_id& w, bool do_decay) {
    ZoneScoped;
    if (w->rains && w->precip != precip_class::none) {
        fill_water_collectors(precip_mm_per_hour(w->precip), w->acidic);
        int wetness = 0;
        time_duration decay_time = 60_turns;
        if (w->precip == precip_class::very_light) {
            wetness = 5;
            decay_time = 5_turns;
        } else if (w->precip == precip_class::light) {
            wetness = 30;
            decay_time = 15_turns;
        } else if (w->precip == precip_class::medium) {
            wetness = 45;
            decay_time = 30_turns;
        } else if (w->precip == precip_class::heavy) {
            decay_time = 45_turns;
            wetness = 60;
        }
        if (do_decay) { g->m.decay_fields_and_scent(decay_time); }
        weather_effect::wet_player(wetness);
    }
    glare(w);

    for (const auto& effect : w->effects) { effect.first(effect.second); }
}

static auto to_string(const weekdays& d) -> std::string {
    static const std::array<std::string, 7> weekday_names = {
        {translate_marker("Sunday"), translate_marker("Monday"), translate_marker("Tuesday"),
         translate_marker("Wednesday"), translate_marker("Thursday"), translate_marker("Friday"),
         translate_marker("Saturday")}};
    static_assert(static_cast<int>(weekdays::SUNDAY) == 0,
                  "weekday_names array is out of sync with weekdays enumeration values");
    return _(weekday_names[static_cast<int>(d)]);
}


constexpr int NUM_FORECAST_PERIODS = 6;

struct forecast_period {
    units::temperature temp_high = -100_f;
    units::temperature temp_low = 100_f;
    std::map<weather_type_id, int> type_counts;
    weekdays week_day = weekdays::MONDAY;
    bool is_day = false;
};

// Script from Wikipedia:
// Current time
// The current time is hour/minute Eastern Standard Time
// Local conditions
// At 8 AM in Falls City, it was sunny. The temperature was 60 degrees, the dewpoint 59,
// and the relative humidity 97%. The wind was west at 6 miles (9.7 km) an hour.
// The pressure was 30.00 inches (762 mm) and steady.
// Regional conditions
// Across eastern Nebraska, southwest Iowa, and northwest Missouri, skies ranged from
// sunny to mostly sunny. It was 60 at Beatrice, 59 at Lincoln, 59 at Nebraska City, 57 at Omaha,
// 59 at Red Oak, and 62 at St. Joseph."
// Forecast
// TODAY...MOSTLY SUNNY. HIGHS IN THE LOWER 60S. NORTHEAST WINDS 5 TO 10 MPH WITH GUSTS UP TO 25
// MPH. TONIGHT...MOSTLY CLEAR. LOWS IN THE UPPER 30S. NORTHEAST WINDS 5 TO 10 MPH. MONDAY...MOSTLY
// SUNNY. HIGHS IN THE LOWER 60S. NORTHEAST WINDS 10 TO 15 MPH. MONDAY NIGHT...PARTLY CLOUDY. LOWS
// AROUND 40. NORTHEAST WINDS 5 TO 10 MPH.

// 0% - No mention of precipitation
// 10% - No mention of precipitation, or isolated/slight chance
// 20% - Isolated/slight chance
// 30% - (Widely) scattered/chance
// 40% or 50% - Scattered/chance
// 60% or 70% - Numerous/likely
// 80%, 90% or 100% - No additional modifiers (i.e. "showers and thunderstorms")
/**
 * Generate textual weather forecast for the specified radio tower.
 */
auto weather_forecast(const point_abs_sm& abs_sm_pos) -> std::string {
    std::string weather_report;
    // Local conditions
    const auto cref =
        get_overmapbuffer(get_avatar().get_dimension())
            .closest_city(tripoint_abs_sm(abs_sm_pos, 0));
    const std::string city_name = cref ? cref.city->name : std::string(_("#####"));
    // Current time
    const weather_manager& weather = get_weather();
    weather_report += string_format(
        //~ %1$s: time of day, %2$s: hour of day, %3$s: city name, %4$s: weather name, %5$s:
        // temperature value
        _("for %1$s:\nCurrently %2$s, %3$s.\nLater "), city_name,
        print_temperature(get_weather().temperature), get_weather().weather_id->name);

    // weather_report += ", the dewpoint ???, and the relative humidity ???.  ";
    // weather_report += "The wind was <direction> at ? mi/km an hour.  ";
    // weather_report += "The pressure was ??? in/mm and steady/rising/falling.";
    //  TODO: wind direction and speed

    // Regional conditions (simulated by choosing a random range containing the current conditions).
    // Adjusted for weather volatility based on how many weather changes are coming up.
    // weather_report += "Across <region>, skies ranged from <cloudiest> to <clearest>.  ";
    // TODO: Add fake reports for nearby cities
    // TODO: fix point types
    const auto abs_ms_pos = tripoint_abs_ms(project_to<coords::ms>(abs_sm_pos), 0);

    const time_point now_hour =
        calendar::turn - time_duration::from_minutes(minute_of_hour<int>(calendar::turn));
    bool now_is_day = is_day(now_hour);

    int last_idx = -1;
    bool last_is_day = now_is_day;
    time_point last_hour = now_hour;

    std::array<forecast_period, NUM_FORECAST_PERIODS> periods = {{}};

    const auto& wgen = weather.get_cur_weather_gen();
    while (true) {
        last_hour += 1_hours;
        // Some types of weather may happen only during the night or during the day,
        // so skip dusk and dawn just to be safe.
        if (is_dusk(last_hour) || is_dawn(last_hour)) { continue; }
        bool new_is_day = is_day(last_hour);
        if (new_is_day != last_is_day) {
            last_is_day = new_is_day;
            last_idx += 1;
            if (last_idx >= NUM_FORECAST_PERIODS) { break; }
            periods[last_idx].is_day = last_is_day;
            periods[last_idx].week_day = day_of_week(last_hour);
        }
        if (last_idx < 0) { continue; }

        forecast_period& period = periods[last_idx];

        w_point w = wgen.get_weather(abs_ms_pos, last_hour, g->get_seed());
        const weather_type_id& new_type = wgen.get_weather_conditions(w);
        period.type_counts[new_type] += 1;
        period.temp_high = std::max(period.temp_high, w.temperature);
        period.temp_low = std::min(period.temp_low, w.temperature);
    }

    for (int i = 0; i < NUM_FORECAST_PERIODS; i++) {
        const forecast_period& period = periods[i];
        const weather_type_id& representative_weather = wgen.choose_representative_weather(
            period.type_counts);
        std::string day;
        if (i == 0) {
            if (period.is_day) {
                day = _("today");
            } else {
                day = _("tonight");
            }
        } else {
            if (period.is_day) {
                day = to_string(period.week_day);
            } else {
                //~ %s is day of week (e.g. Friday Night)
                day = string_format(pgettext("Forecast", "%s Night"), to_string(period.week_day));
            }
        }
        weather_report += string_format(
            //~ %1 is day or night of week (e.g. "Monday", or "Friday Night"),
            //~ %2 is weather type, %3 and %4 are temperatures.
            _("%1$s, between %3$s and %4$s, %2$s.\n"), day, representative_weather->name,
            print_temperature(period.temp_high), print_temperature(period.temp_low));
    }

    return weather_report;
}

/**
 * Print temperature (and convert to Celsius if Celsius display is enabled.)
 */
auto print_temperature(double fahrenheit, int decimals) -> std::string {
    return print_temperature(units::from_fahrenheit(fahrenheit), decimals);
}

auto print_temperature(units::temperature temperature, int decimals) -> std::string {
    const auto text = [&](const double value) { return string_format("%.*f", decimals, value); };

    if (get_option<std::string>("USE_CELSIUS") == "celsius") {
        return string_format(
            pgettext("temperature in Celsius", "%s°C"),
            text(units::to_celsius<double>(temperature)));
    } else if (get_option<std::string>("USE_CELSIUS") == "kelvin") {
        return string_format(
            pgettext("temperature in Kelvin", "%sK"), text(units::to_kelvins<double>(temperature)));
    } else {
        return string_format(
            pgettext("temperature in Fahrenheit", "%sF"),
            text(units::to_fahrenheit<double>(temperature)));
    }
}

/**
 * Print relative humidity (no conversions.)
 */
auto print_humidity(double humidity, int decimals) -> std::string {
    const std::string ret = string_format("%.*f", decimals, humidity);
    return string_format(pgettext("humidity in percent", "%s%%"), ret);
}

/**
 * Print pressure (no conversions.)
 */
auto print_pressure(double pressure, int decimals) -> std::string {
    const std::string ret = string_format("%.*f", decimals, pressure / 10);
    return string_format(pgettext("air pressure in kPa", "%s kPa"), ret);
}

namespace {

auto local_windchill_lowtemp(const windchill_options& opts) -> double {
    /// Model 1, cold wind chill (only valid for temps below 50F)
    /// Is also used as a standard in North America.

    // This model fails when wind is less than 4.8 km/h
    const auto wind_kmh = std::max(4.8, units::to_kmh(opts.wind));
    const auto temperature_c = units::fahrenheit_to_celsius(opts.temperature_f);

    // Temperature is removed at the end, because get_local_windchill is meant to calculate the
    // difference. Source :
    // http://en.wikipedia.org/wiki/Wind_chill#North_American_and_United_Kingdom_wind_chill_index
    const auto windchill_c =
        13.12 + 0.6215 * temperature_c - 11.37 * std::pow(wind_kmh, 0.16)
        + 0.3965 * temperature_c * std::pow(wind_kmh, 0.16) - temperature_c;
    // Convert the difference to Fahrenheit.
    return windchill_c * 9 / 5;
}

auto local_windchill_hightemp(const windchill_options& opts) -> double {
    /// Model 2, warm wind chill

    // Source : http://en.wikipedia.org/wiki/Wind_chill#Australian_Apparent_Temperature
    const auto wind_meters_per_sec = units::to_meters_per_second(opts.wind);
    const auto temperature_c = units::fahrenheit_to_celsius(opts.temperature_f);

    // Cap the vapor pressure term to 50C of extra heat, as this term
    // otherwise grows logistically to an asymptotic value of about 2e7
    // for large values of temperature. This is presumably due to the
    // model being designed for reasonable ambient temperature values,
    // rather than extremely high ones.
    double windchill_c =
        0.33
            * std::min<float>(
                150.00, opts.humidity / 100.00 * 6.105
                            * std::exp(17.27 * temperature_c / (237.70 + temperature_c)))
        - 0.70 * wind_meters_per_sec - 4.00;
    // Convert to Fahrenheit, but omit the '+ 32' because we are only dealing with a piece of the
    // felt air temperature equation.
    return windchill_c * 9 / 5;
}

} // namespace

auto get_local_windchill(const windchill_options& opts) -> int {
    // The function must be continuous and strictly non-decreasing with temperature
    constexpr double low_temp = 30.0;
    constexpr double high_temp = 70.0;
    if (opts.temperature_f >= high_temp) { return std::ceil(local_windchill_hightemp(opts)); }

    // lerp-ing both functions results in a non-monotonous function
    const auto windchill_f_hightemp = local_windchill_hightemp(
        {.temperature_f = high_temp, .humidity = opts.humidity, .wind = opts.wind});
    const auto lowtemp = local_windchill_lowtemp({.temperature_f = low_temp, .wind = opts.wind});
    const auto windchill_f_lowtemp = std::min(windchill_f_hightemp, lowtemp);

    const auto t = (opts.temperature_f - low_temp) / (high_temp - low_temp);
    // Do not use `lerp`: with equal ends a, (1 - t) * a + t * a is not exactly a. If a is a whole
    // number, e.g. -10 at 8 km/h, `ceil` then jumps between -10 and -9 as t changes.
    return std::ceil(windchill_f_lowtemp + (windchill_f_hightemp - windchill_f_lowtemp) * t);
}

auto get_wind_color(units::speed wind) -> nc_color {
    const auto windpower = std::lround(units::to_kmh(wind));
    nc_color windcolor;
    if (windpower < 1) {
        windcolor = c_dark_gray;
    } else if (windpower < 6) {
        windcolor = c_dark_gray;
    } else if (windpower < 12) {
        windcolor = c_light_gray;
    } else if (windpower < 20) {
        windcolor = c_light_gray;
    } else if (windpower < 29) {
        windcolor = c_blue;
    } else if (windpower < 39) {
        windcolor = c_blue;
    } else if (windpower < 50) {
        windcolor = c_light_blue;
    } else if (windpower < 62) {
        windcolor = c_light_blue;
    } else if (windpower < 75) {
        windcolor = c_cyan;
    } else if (windpower < 89) {
        windcolor = c_cyan;
    } else if (windpower < 103) {
        windcolor = c_light_cyan;
    } else if (windpower < 118) {
        windcolor = c_light_cyan;
    } else {
        windcolor = c_white;
    }
    return windcolor;
}

auto get_shortdirstring(int angle) -> std::string {
    std::string dirstring;
    int dirangle = angle;
    if (dirangle <= 23 || dirangle > 338) {
        dirstring = _("N");
    } else if (dirangle <= 68) {
        dirstring = _("NE");
    } else if (dirangle <= 113) {
        dirstring = _("E");
    } else if (dirangle <= 158) {
        dirstring = _("SE");
    } else if (dirangle <= 203) {
        dirstring = _("S");
    } else if (dirangle <= 248) {
        dirstring = _("SW");
    } else if (dirangle <= 293) {
        dirstring = _("W");
    } else {
        dirstring = _("NW");
    }
    return dirstring;
}

auto get_dirstring(int angle) -> std::string {
    // Convert angle to cardinal directions
    std::string dirstring;
    int dirangle = angle;
    if (dirangle <= 23 || dirangle > 338) {
        dirstring = _("North");
    } else if (dirangle <= 68) {
        dirstring = _("North-East");
    } else if (dirangle <= 113) {
        dirstring = _("East");
    } else if (dirangle <= 158) {
        dirstring = _("South-East");
    } else if (dirangle <= 203) {
        dirstring = _("South");
    } else if (dirangle <= 248) {
        dirstring = _("South-West");
    } else if (dirangle <= 293) {
        dirstring = _("West");
    } else {
        dirstring = _("North-West");
    }
    return dirstring;
}

auto get_wind_arrow(int dirangle) -> std::string {
    std::string wind_arrow;
    if (dirangle < 0 || dirangle >= 360) {
        wind_arrow.clear();
    } else if (dirangle <= 23 || dirangle > 338) {
        wind_arrow = "\u21D3";
    } else if (dirangle <= 68) {
        wind_arrow = "\u21D9";
    } else if (dirangle <= 113) {
        wind_arrow = "\u21D0";
    } else if (dirangle <= 158) {
        wind_arrow = "\u21D6";
    } else if (dirangle <= 203) {
        wind_arrow = "\u21D1";
    } else if (dirangle <= 248) {
        wind_arrow = "\u21D7";
    } else if (dirangle <= 293) {
        wind_arrow = "\u21D2";
    } else {
        wind_arrow = "\u21D8";
    }
    return wind_arrow;
}

auto get_local_humidity(double humidity, const weather_type_id& weather, bool sheltered) -> int {
    int tmphumidity = humidity;
    if (sheltered) {
        // Norm for a house?
        tmphumidity = humidity * (100 - humidity) / 100 + humidity;
    } else if (weather->rains && weather->precip >= precip_class::light) {
        tmphumidity = 100;
    }

    return tmphumidity;
}

auto get_local_windpower(const local_wind_options& opts) -> units::speed {
    /**
     *  A player is sheltered if he is underground, in a car, or indoors.
     **/
    if (opts.sheltered) { return {}; }
    const auto wind = open_windpower(opts);
    const auto blocked = is_wind_blocker(
        abs_to_bub(wind_blocker_pos(opts.location, opts.winddirection)));
    return blocked ? wind / 10 : wind;
}

auto is_wind_blocker(const tripoint_bub_ms& location) -> bool {
    return g->m.has_flag("BLOCK_WIND", location);
}

// Beaufort scale in km/h:
// https://www.canada.ca/en/environment-climate-change/services/general-marine-weather-information/understanding-forecasts/beaufort-wind-scale-table.html
auto get_wind_desc(units::speed wind) -> std::string {
    const auto windpower = std::lround(units::to_kmh(wind));
    std::string winddesc;
    if (windpower < 1) {
        winddesc = _("Calm Air");
    } else if (windpower <= 5) {
        winddesc = _("Light Air");
    } else if (windpower <= 11) {
        winddesc = _("Light Breeze");
    } else if (windpower <= 19) {
        winddesc = _("Gentle Breeze");
    } else if (windpower <= 28) {
        winddesc = _("Moderate Breeze");
    } else if (windpower <= 38) {
        winddesc = _("Fresh Breeze");
    } else if (windpower <= 49) {
        winddesc = _("Strong Breeze");
    } else if (windpower <= 61) {
        winddesc = _("Moderate Gale");
    } else if (windpower <= 74) {
        winddesc = _("Gale");
    } else if (windpower <= 88) {
        winddesc = _("Strong Gale");
    } else if (windpower <= 102) {
        winddesc = _("Whole Gale");
    } else if (windpower <= 117) {
        winddesc = _("Violent Storm");
    } else {
        // Anything above Whole Gale is very unlikely to happen and has no additional effects.
        winddesc = _("Hurricane");
    }
    return winddesc;
}

auto convert_wind_to_coord(const int angle) -> rl_vec2d {
    static const std::array<std::pair<int, rl_vec2d>, 9> outputs = {
        {{330, rl_vec2d(0, -1)},
         {301, rl_vec2d(-1, -1)},
         {240, rl_vec2d(-1, 0)},
         {211, rl_vec2d(-1, 1)},
         {150, rl_vec2d(0, 1)},
         {121, rl_vec2d(1, 1)},
         {60, rl_vec2d(1, 0)},
         {31, rl_vec2d(1, -1)},
         {0, rl_vec2d(0, -1)}}};
    for (const std::pair<int, rl_vec2d>& val : outputs) {
        if (angle >= val.first) { return val.second; }
    }
    return rl_vec2d(0, 0);
}

auto warm_enough_to_plant(const tripoint_abs_ms& pos) -> bool {
    // semi-appropriate temperature for most plants
    // exclude underground areas as we check that later
    return (get_weather().get_temperature(pos) >= 10_c || pos.z() < 0);
}

auto warm_enough_to_plant(const tripoint_abs_omt& pos) -> bool {
    return (get_weather().get_temperature(pos) >= 10_c || pos.z() < 0);
}

weather_manager::weather_manager() {
    lightning_active = false;
    weather_override = weather_type_id::NULL_ID();
    nextweather = calendar::before_time_starts;
    temperature = 0_c;
    weather_id = weather_type_id::NULL_ID();
}

weather_manager::~weather_manager() = default;

auto weather_manager::get_cur_weather_gen() const -> const weather_generator& {
    const overmap& om = g->get_cur_om();
    const regional_settings& settings = om.get_settings();
    return settings.weather;
}

auto weather_manager::get_omt_weather_override(
    const tripoint_abs_omt& location, const time_point& when) const -> const weather_type_id* {
    const auto iter = omt_weather_overrides.find(location.xy());
    if (iter == omt_weather_overrides.end()) { return nullptr; }
    if (is_omt_weather_override_expired(iter->second, when)) { return nullptr; }
    return &iter->second.weather;
}

auto weather_manager::has_omt_weather_override(
    const tripoint_abs_omt& location, const time_point& when) const -> bool {
    return get_omt_weather_override(location, when) != nullptr;
}

auto weather_manager::set_omt_weather_override(const omt_weather_override_options& opts) -> void {
    prune_expired_omt_weather_overrides();
    for (const tripoint_abs_omt& location : points_in_radius(opts.center, opts.radius)) {
        omt_weather_overrides.insert_or_assign(
            location.xy(),
            omt_weather_override{
                .weather = opts.weather,
                .expires_at = opts.expires_at,
            });
    }
}

auto weather_manager::clear_omt_weather_override(const tripoint_abs_omt& center, const int radius)
    -> void {
    prune_expired_omt_weather_overrides();
    for (const tripoint_abs_omt& location : points_in_radius(center, radius)) {
        omt_weather_overrides.erase(location.xy());
    }
}

auto weather_manager::clear_all_omt_weather_overrides() -> void { omt_weather_overrides.clear(); }

auto weather_manager::is_omt_weather_override_expired(
    const omt_weather_override& override, const time_point& when) const -> bool {
    return override.expires_at && when >= *override.expires_at;
}

auto weather_manager::get_next_omt_weather_override_expiration() const
    -> std::optional<time_point> {
    std::optional<time_point> earliest_expiration = std::nullopt;
    for (const auto& override : omt_weather_overrides | std::views::values) {
        if (!override.expires_at) { continue; }
        if (!earliest_expiration || *override.expires_at < *earliest_expiration) {
            earliest_expiration = override.expires_at;
        }
    }
    return earliest_expiration;
}

auto weather_manager::prune_expired_omt_weather_overrides() -> void {
    std::erase_if(omt_weather_overrides, [&](const auto& entry) {
        return is_omt_weather_override_expired(entry.second, calendar::turn);
    });
}

auto weather_manager::needs_forced_position_refresh(const tripoint_abs_ms& current_pos) const
    -> bool {
    if (weather_id == weather_type_id::NULL_ID()) { return true; }
    return project_to<coords::sm>(current_pos) != project_to<coords::sm>(last_weather_position);
}

void weather_manager::update_weather() {
    ZoneScoped;

    const tripoint_abs_ms current_pos = g->u.abs_pos();
    prune_expired_omt_weather_overrides();
    w_point& w = weather_precise;
    winddirection = wind_direction_override.value_or(w.winddirection);
    windspeed = windspeed_override.value_or(units::from_kmh(static_cast<int>(w.windpower)));
    if (weather_id && calendar::turn < nextweather && !needs_forced_position_refresh(current_pos)) {
        return;
    }

    const weather_generator& weather_gen = get_cur_weather_gen();
    w = weather_gen.get_weather(current_pos, calendar::turn, g->get_seed());
    weather_type_id old_weather = weather_id;
    if (const weather_type_id* omt_override =
            get_omt_weather_override(project_to<coords::omt>(current_pos), calendar::turn)) {
        weather_id = *omt_override;
    } else {
        weather_id = weather_override ? weather_override : weather_gen.get_weather_conditions(w);
    }
    if (!g->u.has_artifact_with(AEP_BAD_WEATHER)) { weather_override = weather_type_id::NULL_ID(); }

    sfx::do_ambient();
    temperature = w.temperature;
    last_weather_position = current_pos;
    lightning_active = false;
    // Check weather every few turns, instead of every turn.
    // TODO: predict when the weather changes and use that time.
    const auto weather_refresh_rate = activity_time_cadence::weather_refresh();
    const auto max_to_next_weather = calendar::turn + weather_refresh_rate;
    nextweather = time_point::from_turn(
        (to_turn<int>(max_to_next_weather) / to_turns<int>(weather_refresh_rate))
        * to_turns<int>(weather_refresh_rate));
    if (const auto earliest_expiration = get_next_omt_weather_override_expiration();
        earliest_expiration && *earliest_expiration < nextweather) {
        nextweather = *earliest_expiration;
    }
    if (weather_id != old_weather && weather_id->dangerous && g->get_levz() >= 0
        && get_map().is_outside(g->u.bub_pos()) && !g->u.has_activity(ACT_WAIT_WEATHER)) {
        g->cancel_activity_or_ignore_query(
            distraction_type::weather_change,
            string_format(_("The weather changed to %s!"), weather_id->name));
    }

    if (weather_id != old_weather && g->u.has_activity(ACT_WAIT_WEATHER)) {
        g->u.assign_activity(ACT_WAIT_WEATHER, 0, 0);
    }

    if (weather_id->sight_penalty != old_weather->sight_penalty) {
        for (int i = -OVERMAP_DEPTH; i <= OVERMAP_HEIGHT; i++) {
            get_map().set_transparency_cache_dirty(i);
        }
        get_map().set_seen_cache_dirty(tripoint_bub_ms::zero());
    }

    water_temperature = weather_gen.get_water_temperature(
        current_pos, calendar::turn, calendar::config, g->get_seed());

    // Only call on_weather_changed if old_weather was a valid weather type (not initial state)
    if (weather_id != old_weather && old_weather != weather_type_id::NULL_ID()) {
        cata::run_hooks("on_weather_changed", [&, this](auto& params) {
            fill_lua_params(params, old_weather);
        });
    }

    // Only call on_weather_updated if old_weather was valid (not initial state)
    if (old_weather != weather_type_id::NULL_ID()) {
        cata::run_hooks("on_weather_updated", [this](auto& params) { fill_lua_params(params); });
    }
}

auto weather_manager::get_state() const -> weather_state {
    return {
        .weather_id = weather_id,
        .temperature = units::to_celsius<double>(temperature),
        .temperature_f = units::to_fahrenheit<double>(temperature),
        .windspeed = static_cast<int>(std::lround(units::to_kmh(windspeed))),
        .winddirection = winddirection,
        .humidity = weather_precise.humidity,
        .pressure = weather_precise.pressure,
        .is_sheltered = !is_player_outside(),
    };
}

auto weather_manager::fill_lua_params(
    sol::table& params, const std::optional<weather_type_id>& old_weather_id) const -> void {
    const auto s = get_state();
    // The flat keys are kept as they were, so existing mods keep working: ids are strings and
    // the temperatures are whole degrees. `weather` has the exact values.
    params["weather_id"] = s.weather_id.str();
    params["temperature"] = units::to_celsius(temperature);
    params["temperature_f"] = units::to_fahrenheit(temperature);
    params["windspeed"] = s.windspeed;
    params["winddirection"] = s.winddirection;
    params["humidity"] = s.humidity;
    params["pressure"] = s.pressure;
    params["is_sheltered"] = s.is_sheltered;
    params["weather"] = s;
    if (old_weather_id) { params["old_weather_id"] = old_weather_id->str(); }
}

void weather_manager::set_nextweather(time_point t) {
    nextweather = t;
    update_weather();
}

auto weather_manager::get_temperature(const tripoint_abs_ms& location) const -> units::temperature {
    const auto& cached = temperature_cache.find(location);
    if (cached != temperature_cache.end()) { return cached->second; }

    // local modifier
    int temp_mod = 0;

    const auto local_pos = abs_to_bub(location);

    if (!g->new_game && !g->swapping_dimensions) {
        temp_mod += get_heat_radiation(local_pos, false);
        temp_mod += get_convection_temperature(local_pos);
    }

    const int added_f =
        (g->new_game || g->swapping_dimensions) ? 0 : g->m.get_temperature(local_pos) + temp_mod;

    // Calculate base temperature with underground influence
    units::temperature base_temp;
    if (location.z() >= 0) {
        // Surface: full influence from current weather
        base_temp = temperature;
    } else if (!get_option<bool>("UNDERGROUND_TEMPERATURE_INFLUENCED_BY_SURFACE")) {
        // Default behavior: underground is always annual average
        base_temp = temperatures::annual_average;
    } else {
        // Underground: gradual transition to annual average
        if (location.z() <= -3) {
            // Deep underground: always annual average (0% surface influence)
            base_temp = temperatures::annual_average;
        } else {
            // z=-1: 50%, z=-2: 25%
            const double influence_factor = location.z() == -1 ? 0.5 : 0.25;

            const double annual_avg_c = units::to_celsius(temperatures::annual_average);
            const double current_temp_c = units::to_celsius(temperature);
            const double temp_diff_c = current_temp_c - annual_avg_c;
            const double base_temp_c = annual_avg_c + temp_diff_c * influence_factor;
            base_temp = units::from_celsius(base_temp_c);
        }
    }

    const int base_f = units::to_fahrenheit(base_temp);

    // Hack: adding temperatures between temperatures makes no sense
    return units::from_celsius(std::round(units::fahrenheit_to_celsius(base_f + added_f)));
}

auto weather_manager::get_temperature(const tripoint_abs_omt& location) const
    -> units::temperature {
    if (location.z() < 0 && !get_option<bool>("UNDERGROUND_TEMPERATURE_INFLUENCED_BY_SURFACE")) {
        // Default behavior: underground is always annual average
        return temperatures::annual_average;
    }

    auto abs_ms = project_to<coords::ms>(location);
    w_point w = get_cur_weather_gen().get_weather(abs_ms, calendar::turn, g->get_seed());

    if (location.z() >= 0) {
        // Surface: full influence from current weather
        return w.temperature;
    }

    // Underground: gradual transition to annual average
    if (location.z() <= -3) {
        // Deep underground: always annual average (0% surface influence)
        return temperatures::annual_average;
    }

    // z=-1: 50%, z=-2: 25%
    const double influence_factor = location.z() == -1 ? 0.5 : 0.25;

    const double annual_avg_c = units::to_celsius(temperatures::annual_average);
    const double current_temp_c = units::to_celsius(w.temperature);
    const double temp_diff_c = current_temp_c - annual_avg_c;
    const double base_temp_c = annual_avg_c + temp_diff_c * influence_factor;

    return units::from_celsius(base_temp_c);
}

auto weather_manager::get_water_temperature(const tripoint_abs_ms&) const -> units::temperature {
    return water_temperature;
}

void weather_manager::clear_temp_cache() { temperature_cache.clear(); }

namespace weather {

auto is_sheltered(const map& m, const tripoint_bub_ms& p) -> bool {
    const optional_vpart_position vp = m.veh_at(p);

    return (!m.is_outside(p) || p.z() < 0 || (vp && vp->is_inside()));
}

auto is_in_sunlight(const map& m, const tripoint_bub_ms& p, const weather_type_id& weather)
    -> bool {
    // TODO: Remove that game reference and include light in weather data
    return m.is_outside(p) && g->light_level(p.z()) >= 40 && !is_night(calendar::turn)
        && weather->sun_intensity >= sun_intensity_type::light;
}

auto can_see_sky(const map& m, const tripoint_bub_ms& p) -> bool {
    if (!is_sheltered(m, p)) { return true; }
    return std::ranges::any_of(m.points_in_radius(p, 1), [&m](const tripoint_bub_ms& adjacent) {
        return m.inbounds(adjacent) && m.is_outside(adjacent);
    });
}

} // namespace weather

///@}
