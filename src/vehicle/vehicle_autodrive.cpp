#include "avatar.h"
#include "character.h"
#include "coordinates.h"
#include "cuboid_rectangle.h"
#include "debug.h"
#include "enums.h"
#include "flood_fill.h"
#include "game.h"
#include "hash_utils.h"
#include "map/map.h"
#include "map/mapdata.h"
#include "map_iterator.h"
#include "math/point.h"
#include "math/tileray.h"
#include "messages.h"
#include "options.h"
#include "translations.h"
#include "trap.h"
#include "type_id.h"
#include "veh_type.h"
#include "vehicle.h"
#include "vehicle_part.h" // IWYU pragma: associated
#include "vpart_position.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

/*
 * This file contains code that allows a vehicle to be driven by an in-game character (most
 * likely the player character) to some remote destination, following a path of adjacent overmap
 * tile (OMT) coordinates, while avoiding any obstacles along the way.
 *
 * The main entry point is do_autodrive(), which is intended to be called from the do_turn() of
 * a long-running activity. This will cause the driver character to perform one or more driving
 * actions (as long as they have enough moves), which could be steering and/or changing the
 * cruise control speed. The driver may also do nothing if the vehicle is going in the right
 * direction.
 *
 * Most of the logic is inside the private implementation class autodrive_controller, which is
 * instantiated at the beginning of an autodrive activity and cleaned up at the end. This class
 * caches information about the vehicle, driver and the local terrain in order to minimize the
 * amount of computation required on each invocation of do_autodrive().
 *
 * Upon reaching a new overmap tile, as well as once initially, the autodrive algorithm will
 * try to find a path that takes the vehicle from its current position through the current
 * and next OMT in order to reach the 2nd next OMT in the overall path to destination (which
 * is obtained from driver.omt_path). Thus we always plan ahead 2 OMTs worth of navigation,
 * but we only follow the first half of the route, then recompute a new route for the next
 * 2 OMTs. This ensures that we don't drive up to the edge of an OMT only to get stuck due
 * to a large obstacle that can't be driven around from that position (a dead end) and instead
 * we always choose to cross OMT boundaries in a position from which we are guaranteed to be
 * able to continue onward.
 *
 * The pathfinding algorithm being employed is A*. The graph being searched is made up of nodes
 * denoted by x and y coordinates as well as a direction of travel. Since steering changes the
 * vehicle's direction in increments of 15 degrees there are 360/15 possible orientations. By
 * limiting navigation to 2 OMTs at a time we have a maximum search space of 2*24*24*24 nodes.
 * In practice, A* finds a good path after visiting fewer than 50 nodes due to the heuristic
 * function that estimates which nodes are most likely to lead to the destination (which is
 * based on proximity to the "exit zone" leading to the next OMT and whether the vehicle is
 * pointing towards the middle of that zone). Although there can be many paths that we could
 * take to get through to the next OMT, we just take the first one we find since it tends to
 * be the most direct and is usually near-optimal. When the way is blocked we'll either give
 * up after exhausting the search space or after we hit a limit on the search length.
 *
 * In order to build the search graph for A*, we consider every possible map tile and orientation
 * in the search zone and we figure out whether the vehicle's pivot point could be placed there
 * without the vehicle overlapping some obstacle (a collision-free placement). The pivot point
 * is the part of the vehicle that moves the least while steering and is usually between the
 * wheels of the vehicle, closer to the non-steerable ones. The pathfinding problem reduces to
 * finding a path for the pivot point to follow through the set of possible positions and
 * orientations (nodes). In order to figure out the possible connections between nodes (the
 * edges of the graph) we consider a limited set of actions that the driver can perform at
 * each location: nothing, steer left or steer right (possibly more than once). Given a current
 * node, current speed and amount of steering we can predict where the vehicle's pivot point
 * will end up in 1 turn and connect the 2 nodes.
 *
 * In order to keep the search space small we only consider paths traveled at constant speed
 * (otherwise we'd have to add speed as an extra attribute in every node). When we need to
 * compute a new path we first try to use the maximum safe autodrive speed (which is typically
 * much less than the vehicle's max speed). If we can't find a path we cut the speed in half and
 * try again, repeating until we succeed or reach the minimum speed. When the target speed is
 * different from the current speed of the vehicle we try to estimate how long it will take to
 * reach that speed and take that into account when simulating the first few edges (they'll be
 * shorter or longer than the rest).
 *
 * Once we have generated a sequence of nodes to follow, we do not invoke A* again until we reach
 * the next OMT. We simply cache the path and on every subsequent call to do_autodrive() we
 * check where we are on that path, what node we're supposed to reach next and what action we
 * should use to get there. However, sometimes the simplified simulation used to compute the
 * search graph fails to accurately predict where the vehicle will end up. This could be because
 * there was too much error in an approximation (such as time to accelerate) or the driving
 * conditions changed (ran over a mound of dirt that interfered with steering). When such a
 * discrepancy is detected, autodrive will fall back to "safe mode", cutting the speed to the
 * minimum (1 tile per second) and recomputing the path.
 *
 * Since the navigation graph is cached and not updated in response to dynamic obstacles (such
 * as animals) autodrive will also perform collision detection at every turn, before taking
 * any action that may end the turn. If a possible collision is detected autodrive will enter
 * "safe mode", reducing speed and recomputing. If the speed is already at minimum it will
 * abort instead with a warning message.
 *
 * In most cases when autodrive aborts it will not automatically stop the vehicle. Stopping
 * may be undesirable since nearby enemies could get into the vehicle. It is up to the player
 * to either stop or continue driving manually for a while. However, when aborting due to a
 * collision (which happened despite collision detection, i.e. there was a simulation discrepancy
 * near an obstacle) the brakes will be engaged.
 *
 * In order to prevent exploiting the system to navigate in the dark, autodrive will also
 * perform visibility checks. Not being able to see anything in front of the vehicle will
 * immediately cancel (or fail to start) autodrive. If the driver has only partial visibility
 * of the front of the vehicle, safe mode will engage limiting the speed. Furthermore, the
 * driver needs to either see or have map memory for the map tiles in the current OMT; all
 * unseen tiles will be treated as obstacles during pathfinding. In practice, this means
 * that driving at night should only be possible through familiar terrain with limited
 * lights / night vision or through unfamiliar terrain but with good headlights / excellent
 * night vision.
 */

static constexpr int OMT_SIZE = coords::map_squares_per(coords::omt);
static constexpr int NAV_MAP_NUM_OMT = 2;
static constexpr int NAV_MAP_SIZE_X = NAV_MAP_NUM_OMT * OMT_SIZE;
static constexpr int NAV_MAP_SIZE_Y = OMT_SIZE;
static constexpr int NAV_VIEW_PADDING = OMT_SIZE;
static constexpr int NAV_VIEW_SIZE_X = NAV_MAP_SIZE_X + 2 * NAV_VIEW_PADDING;
static constexpr int NAV_VIEW_SIZE_Y = NAV_MAP_SIZE_Y + 2 * NAV_VIEW_PADDING;
static constexpr int TURNING_INCREMENT = 15;
static constexpr int NUM_ORIENTATIONS = 360 / TURNING_INCREMENT;
// min and max speed in tiles/s
static constexpr int CMPS_PER_TPS = static_cast<int>(vehicles::cmps_per_tile);

/**
 * Data type representing a vehicle orientation, which corresponds to an angle that is
 * a multiple of TURNING_INCREMENT degrees, measured from the x axis.
 * Range: [0, NUM_ORIENTATIONS)
 */
enum class orientation : int8_t {
    d0 = 0,
};

/*
 * Rotation amount which is a multiple of 90 degrees.
 */
enum class quad_rotation : int {
    d0 = 0,
    d90,
    d180,
    d270,
};

/**
 * Data type representing the convex hull of a vehicle under a particular rotation.
 */
struct vehicle_profile {
    tileray tdir;
    // Points occupied by the convex hull of the vehicle. Coordinates relative to pivot.
    std::vector<point> occupied_zone;
    // Points to check for collision when moving one step in this direction.
    // Coordinates relative to pivot.
    std::vector<point> collision_points;
};

/**
 * Data type describing how what driving actions to perform at a given location
 * in order to follow the current path to destination.
 */
struct navigation_step {
    tripoint_abs_ms pos;
    orientation steering_dir;
    int target_speed_tps;
};


/**
 * The address of a navigation node, i.e. a position and orientation on the nav map.
 */
// NOLINTNEXTLINE(cata-xy)
struct node_address {
    int16_t x;
    int16_t y;
    orientation facing_dir;
    auto operator==(const node_address& other) const -> bool {
        return x == other.x && y == other.y && facing_dir == other.facing_dir;
    }
    auto get_point() const -> point { return {x, y}; }
};

struct node_address_hasher {
    auto operator()(const node_address& addr) const -> std::size_t {
        std::uint64_t val = addr.x;
        val = (val << 16) + addr.y;
        val = (val << 16) + static_cast<int>(addr.facing_dir);
        return cata::hash64(val);
    }
};

/*
 * A node address annotated with its heuristic score, an approximation of how
 * much it would cost to reach the goal from this node.
 */
struct scored_address {
    struct node_address addr;
    int16_t score;
    auto operator>(const scored_address& other) const -> bool { return score > other.score; }
};

/*
 * Data structure representing a navigation node that is known to be reachable. Contains
 * information about the path to get there and enough information about the state of
 * the vehicle and driver to predict which nodes can be reached on the next turn.
 */
struct navigation_node {
    node_address prev;
    int16_t cost;
    int16_t tileray_steps;
    int16_t speed;
    int8_t target_speed_tps;
    bool is_goal;
};

/*
 * Data type describing a point transformation via translation and rotation.
 */
struct coord_transformation {
    point pre_offset;
    quad_rotation rotation;
    point post_offset;

    auto transform(point p) const -> point;
    auto transform(point p, int z) const -> tripoint;
    auto transform(orientation dir) const -> orientation;
    auto transform(point p, orientation dir) const -> node_address;
    auto inverse() const -> coord_transformation;
};

/*
 * Collection of points for which there is still some check left to do, and a list of points
 * that have already been visited. Used for remembering which points are up/down ramps when
 * evaluating obstacles. Ramps will lead to obstacle-detection on another z-level
 */
struct point_queue {
    std::queue<tripoint_bub_ms> to_check;
    std::unordered_set<tripoint_bub_ms> visited;
    void enqueue(const tripoint_bub_ms& p) {
        if (visited.find(p) == visited.end()) { to_check.push(p); }
    }
};

/**
 * Data structure that caches all the data needed in order to navigate from one
 * OMT to the next OMT along the path to destination. Main components:
 * - the view map (precomputed obstacle positions)
 * - the nav map (valid positions and orientations where the vehicle pivot may be placed)
 * - the navigation path found by A* search
 */
struct auto_navigation_data {
    tripoint_abs_omt current_omt;
    tripoint_abs_omt next_omt;
    tripoint_abs_omt next_next_omt;

    // boundaries of the view map
    half_open_rectangle<point> view_bounds;
    // boundaries of the nav map
    half_open_rectangle<point> nav_bounds;
    // boundaries of the next omt in nav map coords
    half_open_rectangle<point> next_omt_bounds;
    // transformation from nav map to game map coords
    coord_transformation nav_to_map;
    // transformation from view map to game map coords
    coord_transformation view_to_map;
    // transformation from nav map to view map coords
    coord_transformation nav_to_view;

    bool land_ok;
    bool water_ok;
    bool air_ok;
    // the minimum speed to consider driving at, in tiles/s
    // the maximum speed to consider driving at, in tiles/s
    int max_speed_tps;
    // max acceleration
    std::vector<int> acceleration;
    // max amount of steering actions per turn
    int max_steer;

    std::array<vehicle_profile, NUM_ORIENTATIONS> profiles;
    // known obstacles on the view map
    bool is_obstacle[NAV_VIEW_SIZE_X][NAV_VIEW_SIZE_Y];
    // z-level of where the ground is per point on the view map
    // Almost always same as the OMT's z, but might differ per mapsquare if we are driving up or
    // down ramps
    int ground_z[NAV_VIEW_SIZE_X][NAV_VIEW_SIZE_Y];
    // where on the nav map the vehicle pivot may be placed
    bool valid_positions[NUM_ORIENTATIONS][NAV_MAP_SIZE_X][NAV_MAP_SIZE_Y];
    // node addresses that are valid end positions
    std::unordered_set<node_address, node_address_hasher> goal_zone;
    // the middle of the goal zone, in nav map coords
    std::array<point, NAV_MAP_NUM_OMT> goal_points;

    // computed path to next OMT
    std::vector<navigation_step> path;

    void clear() {
        current_omt = {0, 0, -100};
        path.clear();
    }
    auto profile(orientation dir) -> vehicle_profile& { return profiles.at(static_cast<int>(dir)); }
    auto profile(orientation dir) const -> const vehicle_profile& {
        return profiles.at(static_cast<int>(dir));
    }
    auto valid_position(orientation dir, point p) -> bool& {
        return valid_positions[static_cast<int>(dir)][p.x][p.y];
    }
    auto valid_position(orientation dir, point p) const -> bool {
        return valid_positions[static_cast<int>(dir)][p.x][p.y];
    }
    auto valid_position(const node_address& addr) const -> bool {
        return valid_position(addr.facing_dir, point(addr.x, addr.y));
    }
    // transforms a point from map coords into view map coords
    point to_view(const tripoint_abs_ms& p) const {
        return view_to_map.inverse().transform(p.raw().xy());
    }
    // transforms a point from map bub coords into view map coords
    point to_view(const tripoint_bub_ms& p) const { return to_view(bub_to_abs(p)); }
    // returns `p` adjusted so that the z-level is placed on the ground
    template <typename Tripoint> Tripoint adjust_z(const Tripoint& p) const;
};

enum class collision_check_result : int { ok, no_visibility, close_obstacle, slow_down };

class vehicle::autodrive_controller {
public:
    explicit autodrive_controller(const vehicle& driven_veh, const Character& driver);
    auto get_driver() -> const Character& { return driver; }
    auto get_data() -> const auto_navigation_data& { return data; }
    void check_safe_speed();
    auto compute_next_step() -> std::optional<navigation_step>;
    auto check_collision_zone(orientation turn_dir) -> collision_check_result;
    void reduce_speed();

private:
    const vehicle& driven_veh;
    const Character& driver;
    auto_navigation_data data;

    void compute_coordinates();
    auto check_drivable(tripoint_bub_ms pt, bool body = false) const -> bool;
    void compute_obstacles();
    void enqueue_if_ramp(point_queue& ramp_points, const map& here, const tripoint_bub_ms& p) const;
    void compute_obstacles_from_enqueued_ramp_points(point_queue& ramp_points, const map& here);
    auto compute_profile(orientation facing) const -> vehicle_profile;
    void compute_valid_positions();
    void compute_goal_zone();
    void precompute_data();
    auto compute_node_score(const node_address& addr, const navigation_node& node) const
        -> scored_address;
    void compute_next_nodes(
        const node_address& addr, const navigation_node& node, int target_speed_tps,
        std::vector<std::pair<node_address, navigation_node>>& next_nodes) const;
    auto compute_path(int speed_tps) const -> std::optional<std::vector<navigation_step>>;
};


static auto all_orientations() -> const std::array<orientation, NUM_ORIENTATIONS>& {
    static const auto orientations_array = [] {
        std::array<orientation, NUM_ORIENTATIONS> ret;
        for (int i = 0; i < NUM_ORIENTATIONS; i++) { ret[i] = static_cast<orientation>(i); }
        return ret;
    }();
    return orientations_array;
}

/*
 * Normalize an orientation value to the range [0, NUM_ORIENTATIONS-1] using modular arithmetic.
 */
static auto normalize_orientation(int steering_turns) -> orientation {
    steering_turns %= NUM_ORIENTATIONS;
    // beware that x % N < 0 when x < 0
    if (steering_turns < 0) { steering_turns += NUM_ORIENTATIONS; }
    return static_cast<orientation>(steering_turns);
}

static auto to_orientation(units::angle angle) -> orientation {
    return normalize_orientation(std::lround(units::to_degrees(angle) / TURNING_INCREMENT));
}

static auto to_string(orientation dir) -> std::string {
    return std::to_string(static_cast<int>(dir));
}

static auto operator-(const orientation& dir) -> orientation {
    return static_cast<orientation>((NUM_ORIENTATIONS - static_cast<int>(dir)) % NUM_ORIENTATIONS);
}

static auto operator+(const orientation& dir1, const orientation& dir2) -> orientation {
    return static_cast<orientation>(
        (static_cast<int>(dir1) + static_cast<int>(dir2)) % NUM_ORIENTATIONS);
}

static auto operator-(const orientation& dir1, const orientation& dir2) -> orientation {
    return dir1 + -dir2;
}

static auto operator+(const orientation& dir, int steering_turns) -> orientation {
    return dir + normalize_orientation(steering_turns);
}

static auto operator-(const quad_rotation& rot) -> quad_rotation {
    return static_cast<quad_rotation>((4 - static_cast<int>(rot)) % 4);
}

static auto operator+(const quad_rotation& rot1, const quad_rotation& rot2) -> quad_rotation {
    return static_cast<quad_rotation>((static_cast<int>(rot1) + static_cast<int>(rot2)) % 4);
}

static auto operator-(const quad_rotation& rot1, const quad_rotation& rot2) -> quad_rotation {
    return rot1 + -rot2;
}

static auto operator+(const orientation& dir, const quad_rotation& rot) -> orientation {
    return dir + static_cast<orientation>(static_cast<int>(rot) * NUM_ORIENTATIONS / 4);
}

static auto operator+=(orientation& dir, const quad_rotation& rot) -> orientation& {
    return dir = dir + rot;
}

static auto to_angle(const orientation& dir) -> units::angle {
    return units::from_degrees(static_cast<int>(dir) * TURNING_INCREMENT);
}

/*
 * Returns the difference between two orientation values, normalized to the range
 * [-NUM_ORIENTATIONS/2, NUM_ORIENTATIONS/2) via modular arithmetic.
 */
static auto orientation_diff(const orientation& dir1, const orientation& dir2) -> int {
    return static_cast<int>(dir1 - dir2 + quad_rotation::d180) - NUM_ORIENTATIONS / 2;
}

/*
 * Returns the angle of the given point, which must lie on either axis
 */
static auto to_quad_rotation(point pt) -> quad_rotation {
    if (pt.x > 0) {
        return quad_rotation::d0;
    } else if (pt.x < 0) {
        return quad_rotation::d180;
    } else if (pt.y > 0) {
        return quad_rotation::d90;
    } else {
        return quad_rotation::d270;
    }
}

static auto make_node_address(point pos, orientation dir) -> node_address {
    return {static_cast<int16_t>(pos.x), static_cast<int16_t>(pos.y), dir};
}

/*
 * Computes atan2(dy, dx) in "orientation" units. Optimized to use only integer
 * arithmetic and table lookups since it's used in the inner loop of A*.
 */
// NOLINTNEXTLINE(cata-xy)
static auto approx_orientation(int dx, int dy) -> orientation {
    orientation ret = orientation::d0;
    if (dy < 0) {
        dx *= -1;
        dy *= -1;
        ret += quad_rotation::d180;
    }
    if (dx < 0) {
        std::swap(dx, dy);
        dy *= -1;
        ret += quad_rotation::d90;
    }
    if (dy > dx) {
        ret = ret + quad_rotation::d90 - approx_orientation(dy, dx);
    } else if (dy > 0) {
        static const auto atan_table = [] {
            constexpr int table_size = 101;
            std::array<orientation, table_size> table;
            for (int i = 0; i < table_size; i++) {
                table[i] = to_orientation(
                    units::from_radians(std::atan(1.0 * i / (table_size - 1))));
            }
            return table;
        }();
        ret = ret + atan_table[dy * 100 / dx];
    }
    return ret;
}

static auto rotate(point p, quad_rotation rotation) -> point {
    switch (rotation) {
        case quad_rotation::d0:
            return p;
        case quad_rotation::d90:
            return {-p.y - 1, p.x};
        case quad_rotation::d180:
            return {-p.x - 1, -p.y - 1}; // NOLINT(cata-use-point-arithmetic)
        case quad_rotation::d270:
            return {p.y, -p.x - 1};
    }
    return p;
}

auto coord_transformation::transform(point p) const -> point {
    return rotate(p - pre_offset, rotation) + post_offset;
}

auto coord_transformation::transform(point p, int z) const -> tripoint {
    return tripoint(transform(p), z);
}

auto coord_transformation::transform(orientation dir) const -> orientation {
    return dir + rotation;
}

auto coord_transformation::transform(point p, orientation dir) const -> node_address {
    return make_node_address(transform(p), transform(dir));
}

auto coord_transformation::inverse() const -> coord_transformation {
    return {post_offset, -rotation, pre_offset};
}

static auto signum(int val) -> int { return (0 < val) - (val < 0); }

template <typename Tripoint> Tripoint auto_navigation_data::adjust_z(const Tripoint& p) const {
    if (!land_ok) { return p; }
    const point pt_view = to_view(p);
    if (!view_bounds.contains(pt_view)) { return p; }
    return Tripoint(tripoint(p.raw().xy(), ground_z[pt_view.x][pt_view.y]));
}

void vehicle::autodrive_controller::compute_coordinates() {
    data.view_bounds = {point_zero, {NAV_VIEW_SIZE_X, NAV_VIEW_SIZE_Y}};
    data.nav_bounds = {point_zero, {NAV_MAP_SIZE_X, NAV_MAP_SIZE_Y}};
    data.next_omt_bounds = {{OMT_SIZE, 0}, {OMT_SIZE * 2, OMT_SIZE}};

    const tripoint_rel_omt omt_diff = data.next_omt - data.current_omt;
    quad_rotation next_dir = to_quad_rotation(omt_diff.raw().xy());
    point mid_omt(OMT_SIZE / 2, OMT_SIZE / 2);
    const tripoint_abs_ms abs_mid_omt = project_to<coords::ms>(data.current_omt) + mid_omt;

    data.nav_to_view = {point_zero, quad_rotation::d0, {NAV_VIEW_PADDING, NAV_VIEW_PADDING}};
    data.nav_to_map = {mid_omt, next_dir, abs_mid_omt.raw().xy()};
    data.view_to_map = data.nav_to_map;
    data.view_to_map.pre_offset += data.nav_to_view.post_offset;
}

auto vehicle::autodrive_controller::compute_profile(orientation facing) const -> vehicle_profile {
    vehicle_profile ret;

    auto angle = to_angle(facing);
    tileray tdir(angle);
    ret.tdir = tdir;
    std::map<int, std::pair<int, int>> extent_map;
    const auto pivot = driven_veh.pivot_point();
    for (const vehicle_part& part : driven_veh.parts) {
        if (part.removed) { continue; }
        point_rel_ms pos;
        driven_veh.coord_translate(angle, pivot, part.mount, pos);
        if (!extent_map.contains(pos.y())) {
            extent_map[pos.y()] = {pos.x(), pos.x()};
        } else {
            auto& extent = extent_map[pos.y()];
            extent.first = std::min(extent.first, pos.x());
            extent.second = std::max(extent.second, pos.x());
        }
    }
    for (const auto& extent : extent_map) {
        const int y = extent.first;
        const int x_min = extent.second.first;
        const int x_max = extent.second.second;
        for (int x = x_min; x <= x_max; x++) { ret.occupied_zone.emplace_back(x, y); }
    }

    // figure out the maximum amount of displacement that can happen from advancing the
    // tileray a single step by advancing it a bunch of times and reducing the x and y
    // components of the displacement to at most 1
    constexpr int far_advance = 100;
    tdir.advance(far_advance);
    const point increment(signum(tdir.dx()), signum(tdir.dy()));
    // compute the subset of vehicle points that would move to previously unoccupied spots
    // (a.k.a. "moving first") when the vehicle moves one step; these are the only points
    // we need to check for collision when the vehicle is moving in this direction
    const std::unordered_set<point>
        occupied_set(ret.occupied_zone.begin(), ret.occupied_zone.end());
    for (point pt : ret.occupied_zone) {
        if (!occupied_set.contains(pt + increment)) { ret.collision_points.emplace_back(pt); }
    }
    return ret;
}


// Return true if the map tile at the given position (in map coordinates)
// can be driven on (not an obstacle).
// The logic should match what is in vehicle::part_collision().
auto vehicle::autodrive_controller::check_drivable(tripoint_bub_ms pt, bool body) const -> bool {
    const map& here = get_map();
    if (!body) {
        const auto lowest = driven_veh.min_mount_z();
        for (const auto& part : driven_veh.parts) {
            if (!part.removed && part.mount.z() != lowest
                && !check_drivable(pt + tripoint_rel_ms(0, 0, part.mount.z()), true)) {
                return false;
            }
        }
        pt.z() += lowest;
    }

    // check if another vehicle is there; tiles occupied by the current
    // vehicle are evidently drivable
    const optional_vpart_position ovp = here.veh_at(pt);
    if (ovp) {
        // Known corner case: some furniture can be driven over, but will collide with
        // wheel parts; if the vehicle starts over such a furniture we'll mark that tile
        // as safe and may collide with it by turning; however if we mark it unsafe
        // we'll have no viable paths away from the starting point.
        return &ovp->vehicle() == &driven_veh;
    }

    const auto pt_abs = bub_to_abs(pt);
    const tripoint_abs_omt pt_omt = project_to<coords::omt>(pt_abs);
    // only check visibility for the current OMT, we'll check other OMTs when
    // we reach them
    if (!body && pt_omt.xy() == data.current_omt.xy()) {
        // driver must see the tile or have seen it before in order to plan a route over it
        if (!driver.sees(pt)) {
            if (!driver.is_avatar()) {
                return false;
            } else if (!driver.as_avatar()->has_memorized_tile_for_autodrive(pt_abs)) {
                // apparently open air doesn't get memorized, so pretend it is or else
                // we can't fly helicopters due to the many unseen tiles behind the driver
                if (!(data.air_ok && here.ter(pt) == t_open_air)) { return false; }
            }
        }
    }

    // check for creatures
    // TODO: padding around monsters
    Creature* critter = g->critter_at(pt, true);
    if (critter && driver.sees(*critter)) { return false; }

    // check for furniture that hinders movement; furniture with 0 move cost
    // can be driven on
    const furn_id furniture = here.furn(pt);
    if (furniture != f_null && furniture.obj().movecost != 0) { return false; }

    const ter_id terrain = here.ter(pt);
    if (terrain == t_null) { return false; }
    if (body) { return terrain.obj().movecost > 0 && terrain.obj().has_flag(TFLAG_NO_FLOOR); }
    // open air is an obstacle to non-flying vehicles; it is drivable
    // for flying vehicles
    if (terrain == t_open_air) { return data.air_ok; }
    // Do not drive over visible traps. Check them after open air, because every open air
    // tile has a ledge trap that is always visible.
    if (here.can_see_trap_at(pt, driver)) { return false; }
    const ter_t& terrain_type = terrain.obj();
    // watercraft can drive on water
    if (data.water_ok && terrain_type.has_flag(TFLAG_SWIMMABLE)) { return true; }
    // remaining checks are for land-based navigation
    if (!data.land_ok) { return false; }
    // avoid pits and other traps in the terrain. The driver sees them with the terrain.
    if (terrain_type.trap != tr_null) { return false; }
    // NOLINTNEXTLINE(bugprone-branch-clone)
    if (terrain_type.movecost <= 0) {
        // walls and other impassable terrain
        return false;
    } else if (terrain_type.movecost == 2 || terrain_type.has_flag("NOCOLLIDE")) {
        // terrain with neutral move cost or tagged with NOCOLLIDE will never cause
        // collisions
        return true;
    } else if (terrain_type.bash.str_max >= 0 && !terrain_type.bash.bash_below
               && !terrain_type.has_flag("VEH_TREAT_AS_BASH_BELOW")) {
        // bashable terrain (but not bashable floors) will cause collisions
        return false;
    } else if (terrain_type.has_flag(TFLAG_LIQUID)) {
        // water and lava
        return false;
    }
    return true;
}

void vehicle::autodrive_controller::compute_obstacles() {
    const map& here = get_map();
    const int z = data.current_omt.z();
    point_queue ramp_points;
    for (int dx = 0; dx < NAV_VIEW_SIZE_X; dx++) {
        for (int dy = 0; dy < NAV_VIEW_SIZE_Y; dy++) {
            const tripoint abs_map_pt = data.view_to_map.transform(point(dx, dy), z);
            const tripoint_bub_ms p = abs_to_bub(tripoint_abs_ms(abs_map_pt));
            data.is_obstacle[dx][dy] = !check_drivable(p);
            data.ground_z[dx][dy] = z;
            enqueue_if_ramp(ramp_points, here, p);
        }
    }
    compute_obstacles_from_enqueued_ramp_points(ramp_points, here);
}

// Checks whether `p` is a drivable ramp up or down,
// and if so adds the ramp's destination tripoint to `ramp_points`
void vehicle::autodrive_controller::enqueue_if_ramp(
    point_queue& ramp_points, const map& here, const tripoint_bub_ms& p) const {
    if (!data.land_ok) { return; }
    ramp_points.visited.emplace(p);
    const auto road = p + tripoint_rel_ms(0, 0, driven_veh.min_mount_z());
    if (p.z() + driven_veh.max_mount_z() < OVERMAP_HEIGHT
        && here.ter(road).obj().has_flag("RAMP_UP")) {
        ramp_points.enqueue(p + tripoint_above);
    }
    if (road.z() > -OVERMAP_DEPTH && here.ter(road).obj().has_flag("RAMP_DOWN")) {
        ramp_points.enqueue(p + tripoint_below);
    }
}

// Flood-fills from all enqueued points of up or down ramps. For each connected point, we
// set `is_obstacle` and `ground_z` again, based on whether they are an obstacle or not on
// this zlevel.
void vehicle::autodrive_controller::compute_obstacles_from_enqueued_ramp_points(
    point_queue& ramp_points, const map& here) {
    auto is_drivable = [this, &here](const tripoint_bub_ms& p) {
        return here.inbounds(p) && check_drivable(p);
    };
    while (!ramp_points.to_check.empty()) {
        const tripoint_bub_ms ramp_point = ramp_points.to_check.front();
        ramp_points.to_check.pop();
        for (const tripoint_bub_ms& p :
             ff::point_flood_fill_4_connected(ramp_point, ramp_points.visited, is_drivable)) {
            const point pt_view = data.to_view(p);
            if (!data.view_bounds.contains(pt_view)) { continue; }
            // We now know that point p is drivable (and not an obstacle) on this zlevel, since
            // it passed the is_drivable check.
            if (data.is_obstacle[pt_view.x][pt_view.y]) {
                // We have examined this point previously on a different zlevel but concluded
                // that it was an obstacle at that zlevel. But on this zlevel it is apparently
                // not an obstacle, so this must be our ground level.
                data.ground_z[pt_view.x][pt_view.y] = p.z();
            } else {
                data.ground_z[pt_view.x][pt_view.y] =
                    std::min(data.ground_z[pt_view.x][pt_view.y], p.z());
            }
            data.is_obstacle[pt_view.x][pt_view.y] = false;
            enqueue_if_ramp(ramp_points, here, p);
        }
    }
}

void vehicle::autodrive_controller::compute_valid_positions() {
    const coord_transformation veh_rot = {point_zero, -data.nav_to_map.rotation, point_zero};
    for (orientation facing : all_orientations()) {
        const vehicle_profile& profile = data.profile(data.nav_to_map.transform(facing));
        for (int mx = 0; mx < NAV_MAP_SIZE_X; mx++) {
            for (int my = 0; my < NAV_MAP_SIZE_Y; my++) {
                const point nav_pt(mx, my);
                bool valid = true;
                for (point veh_pt : profile.occupied_zone) {
                    const point view_pt =
                        data.nav_to_view.transform(nav_pt) + veh_rot.transform(veh_pt)
                        - veh_rot.transform(point_zero);
                    if (!data.view_bounds.contains(view_pt)
                        || data.is_obstacle[view_pt.x][view_pt.y]) {
                        valid = false;
                        break;
                    }
                }
                data.valid_position(facing, nav_pt) = valid;
            }
        }
    }
}

void vehicle::autodrive_controller::compute_goal_zone() {
    data.goal_zone.clear();
    coord_transformation goal_transform;
    if (data.next_next_omt.xy() != data.next_omt.xy()) {
        // set the goal at the edge of next_omt and next_next_omt (in next_omt
        // space, pointing towards next_next_omt)
        const point next_omt_middle(OMT_SIZE + OMT_SIZE / 2, OMT_SIZE / 2);
        const tripoint_rel_omt omt_diff = data.next_next_omt - data.next_omt;
        const quad_rotation rotation =
            to_quad_rotation(omt_diff.raw().xy()) - data.nav_to_map.rotation;
        goal_transform = {next_omt_middle, rotation, next_omt_middle};
    } else {
        // set the goal at the edge of cur_omt and next_omt (in next_omt space,
        // pointing away from cur_omt)
        goal_transform = {point(OMT_SIZE - 1, 0), quad_rotation::d0, point_zero};
    }
    constexpr int max_turns = NUM_ORIENTATIONS / 8 + 1;
    const int x = 2 * OMT_SIZE - 1;
    for (int turns = -max_turns; turns <= max_turns; turns++) {
        const orientation dir = orientation::d0 + turns;
        static_assert(NAV_MAP_SIZE_Y == OMT_SIZE, "Unexpected nav map size");
        for (int y = 0; y < OMT_SIZE; y++) {
            const point pt(x, y);
            const node_address addr = goal_transform.transform(pt, dir);
            if (data.valid_position(addr)) { data.goal_zone.insert(addr); }
        }
    }
    data.goal_points[0] = point(OMT_SIZE, OMT_SIZE / 2 - 1);
    data.goal_points[1] = goal_transform.transform(point(x, OMT_SIZE / 2 - 1));
}

void vehicle::autodrive_controller::precompute_data() {

    const int MAX_SPEED_TPS = driven_veh.max_autodrive_speed;
    const tripoint_abs_omt current_omt = project_to<coords::omt>(driven_veh.abs_ms_location());
    const tripoint_abs_omt next_omt = driver.omt_path.back();
    const tripoint_abs_omt next_next_omt =
        driver.omt_path.size() >= 2 ? driver.omt_path[driver.omt_path.size() - 2] : next_omt;
    if (current_omt != data.current_omt || next_omt != data.next_omt
        || next_next_omt != data.next_next_omt) {
        data.current_omt = current_omt;
        data.next_omt = next_omt;
        data.next_next_omt = next_next_omt;

        // initialize car and driver properties
        data.land_ok = driven_veh.valid_wheel_config();
        data.water_ok = driven_veh.can_float();
        data.air_ok = driven_veh.is_aircraft();
        data.max_speed_tps = std::min(MAX_SPEED_TPS, driven_veh.safe_velocity() / CMPS_PER_TPS);
        data.acceleration.resize(data.max_speed_tps);
        for (int speed_tps = 0; speed_tps < data.max_speed_tps; speed_tps++) {
            data.acceleration[speed_tps] = driven_veh.acceleration(true, speed_tps * CMPS_PER_TPS);
        }
        // TODO: compute from driver's skill and speed stat
        // TODO: change it during simulation based on vehicle speed and terrain
        // or maybe just keep track of player moves?
        data.max_steer = 1;
        for (orientation dir : all_orientations()) { data.profile(dir) = compute_profile(dir); }

        // initialize navigation data
        compute_coordinates();
        compute_obstacles();
        compute_valid_positions();
        compute_goal_zone();
        data.path.clear();
    }
}

static auto make_start_node(const node_address& start, const vehicle& driven_veh)
    -> navigation_node {
    navigation_node ret;
    ret.prev = start;
    ret.cost = 0;
    ret.tileray_steps = driven_veh.face.get_steps();
    ret.speed = driven_veh.velocity;
    ret.target_speed_tps = 0;
    ret.is_goal = false;
    return ret;
}

auto vehicle::autodrive_controller::compute_node_score(
    const node_address& addr, const navigation_node& node) const -> scored_address {
    // TODO: tweak this
    constexpr int cost_mult = 1;
    constexpr int forward_dist_mult = 10;
    constexpr int side_dist_mult = 16;
    constexpr int angle_mult = 2;
    constexpr int nearness_penalty = 15;
    scored_address ret{addr, 0};
    ret.score += cost_mult * node.cost;
    if (node.is_goal) { return ret; }
    static const point neighbor_deltas[4] = {point_east, point_south, point_west, point_north};
    for (point neighbor_delta : neighbor_deltas) {
        const point p = addr.get_point() + neighbor_delta;
        if (!data.nav_bounds.contains(p) || !data.valid_position(addr.facing_dir, p)) {
            ret.score += nearness_penalty;
        }
    }
    const int omt_index =
        std::min(std::max(addr.x / OMT_SIZE, 0), static_cast<int>(data.goal_points.size()) - 1);
    const point waypoint_delta = data.goal_points[omt_index] - addr.get_point();
    const point goal_delta = data.goal_points.back() - addr.get_point();
    const orientation waypoint_dir = approx_orientation(waypoint_delta.x, waypoint_delta.y);
    ret.score += forward_dist_mult * std::abs(goal_delta.x);
    ret.score += side_dist_mult * std::abs(goal_delta.y);
    if (waypoint_delta.x > OMT_SIZE / 4) {
        ret.score += angle_mult * std::abs(orientation_diff(addr.facing_dir, waypoint_dir));
    }
    return ret;
}


void vehicle::autodrive_controller::compute_next_nodes(
    const node_address& addr, const navigation_node& node, int target_speed_tps,
    std::vector<std::pair<node_address, navigation_node>>& next_nodes) const {
    constexpr int move_cost = 0;
    constexpr int steering_cost = 1;
    const int sign = target_speed_tps > 0 ? 1 : -1;
    const int target_speed = target_speed_tps * CMPS_PER_TPS;
    const int cur_omt = addr.x / OMT_SIZE;
    int next_speed = target_speed;
    int num_tiles_to_move = std::abs(target_speed_tps);
    if (target_speed_tps > 1 && node.speed < target_speed) {
        const int cur_tps =
            std::min(std::max(node.speed / CMPS_PER_TPS, 0), data.max_speed_tps - 1);
        next_speed =
            std::min(std::max<int>(node.speed, 0) + data.acceleration[cur_tps], target_speed);
        num_tiles_to_move = next_speed / CMPS_PER_TPS;
    }
    for (int steer = -data.max_steer; steer <= data.max_steer; steer++) {
        node_address next_addr = addr;
        next_addr.facing_dir = addr.facing_dir + steer;
        tileray tdir = data.profile(next_addr.facing_dir).tdir;
        if (steer == 0) { tdir.advance(node.tileray_steps); }
        bool ok = true;
        bool goal_found = false;
        for (int i = 0; i < num_tiles_to_move && ok; i++) {
            tdir.advance(sign);
            next_addr.x += tdir.dx();
            next_addr.y += tdir.dy();
            if (!data.nav_bounds.contains(next_addr.get_point())) {
                // it's ok to go out of bounds only from the "next" omt and only
                // after crossing the goal zone
                if (cur_omt == 0 || !goal_found) { ok = false; }
            } else if (!data.valid_position(next_addr)) {
                ok = false;
            } else if (!goal_found && data.goal_zone.contains(next_addr)) {
                goal_found = true;
            }
        }
        if (!ok) { continue; }
        const int next_omt = next_addr.x / OMT_SIZE;
        if (next_omt < cur_omt) {
            // no going back to a previous omt
            continue;
        }
        navigation_node next_node;
        next_node.prev = addr;
        next_node.tileray_steps = num_tiles_to_move + (!steer ? node.tileray_steps : 0);
        // TODO: improve this
        next_node.cost = node.cost + move_cost * num_tiles_to_move + (steer ? steering_cost : 0);
        next_node.speed = next_speed;
        next_node.target_speed_tps = target_speed_tps;
        next_node.is_goal = goal_found;
        next_nodes.emplace_back(next_addr, next_node);
    }
}

auto vehicle::autodrive_controller::compute_path(int speed_tps) const
    -> std::optional<std::vector<navigation_step>> {
    if (speed_tps == 0 || speed_tps < -1) { return std::nullopt; }
    // TODO: tweak this
    constexpr size_t max_search_count = 10000;
    std::vector<navigation_step> ret;
    // TODO: check simple reachability first and bail out or set upper bound on node score
    std::unordered_map<node_address, navigation_node, node_address_hasher> known_nodes;
    std::priority_queue<scored_address, std::vector<scored_address>, std::greater<>> open_set;
    const tripoint_abs_ms veh_pos = driven_veh.abs_ms_location();
    const node_address start = data.nav_to_map.inverse().transform(
        veh_pos.raw().xy(), to_orientation(driven_veh.face.dir()));
    known_nodes.emplace(start, make_start_node(start, driven_veh));
    open_set.push(scored_address{start, 0});
    std::vector<std::pair<node_address, navigation_node>> next_nodes;
    while (!open_set.empty()) {
        const node_address cur_addr = open_set.top().addr;
        open_set.pop();
        const navigation_node& cur_node = known_nodes[cur_addr];
        if (cur_node.is_goal) {
            node_address addr = cur_addr;
            while (!(addr == start)) {
                const navigation_node& node = known_nodes.at(addr);
                const node_address& prev = node.prev;
                const tripoint_abs_ms prev_loc(
                    data.nav_to_map.transform(prev.get_point(), data.current_omt.z()));
                ret.emplace_back(navigation_step{
                    data.adjust_z(prev_loc), data.nav_to_map.transform(addr.facing_dir),
                    node.target_speed_tps});
                addr = prev;
            }
            return ret;
        }
        next_nodes.clear();
        compute_next_nodes(cur_addr, cur_node, speed_tps, next_nodes);
        for (const auto& next : next_nodes) {
            const node_address& next_addr = next.first;
            const navigation_node& next_node = next.second;
            auto iter = known_nodes.find(next_addr);
            if (iter != known_nodes.end()) {
                const navigation_node& other_node = iter->second;
                if (next_node.cost < other_node.cost) {
                    const bool same_dir = cur_addr.facing_dir == next_addr.facing_dir;
                    const bool dir_multiple_45 = static_cast<int>(next_addr.facing_dir) % 3 == 0;
                    if ((!same_dir && next_node.tileray_steps == 1) || dir_multiple_45) {
                        iter->second = next_node;
                    }
                }
            } else if (known_nodes.size() < max_search_count) {
                known_nodes[next_addr] = next_node;
                open_set.push(compute_node_score(next_addr, next_node));
            }
        }
    }
    return std::nullopt;
}

vehicle::autodrive_controller::autodrive_controller(
    const vehicle& driven_veh, const Character& driver)
    : driven_veh(driven_veh),
      driver(driver) {
    data.clear();
}

void vehicle::autodrive_controller::check_safe_speed() {
    // We normally drive at or below the vehicle's "safe speed" (beyond which the engine starts
    // taking damage). We normally determine this at the beginning of path planning and cache it.
    // However, sometimes the vehicle's safe speed may drop (e.g. amphibious vehicle entering
    // water), so this extra check is needed to adjust our max speed.
    int safe_speed_tps = driven_veh.safe_velocity() / CMPS_PER_TPS;
    if (data.max_speed_tps > safe_speed_tps) { data.max_speed_tps = safe_speed_tps; }
}

auto vehicle::autodrive_controller::check_collision_zone(orientation turn_dir)
    -> collision_check_result {
    const auto veh_pos = driven_veh.bub_ms_location();
    const auto& here = get_map();
    const auto seat = here.veh_at(driver.bub_pos());
    // adjust_z already accounts for the ramp, so add only the driver's local deck height.
    const auto deck = seat && &seat->vehicle() == &driven_veh ? seat->mount().z() : 0;
    const auto eye_offset = tripoint_rel_ms(0, 0, deck);

    // first check if we have any visibility in front, to prevent blind driving
    tileray face_dir = driven_veh.face;
    face_dir.advance();
    const point forward_offset(face_dir.dx(), face_dir.dy());
    bool changed_zlevel = false;
    bool blind = true;
    for (point p : data.profile(to_orientation(face_dir.dir())).collision_points) {
        const tripoint_bub_ms next = data.adjust_z(veh_pos + forward_offset + p);
        if (driver.sees(next + eye_offset)) { blind = false; }
        // Known quirk: the player does not always see points above or below when driving
        // up or down ramps, which makes this check think that we should stop pathfinding.
        // So here we allow having no visibility in case the path changes zlevel.
        // Checks further down below in this method will make sure that we instead slow down.
        changed_zlevel |= (next.z() != veh_pos.z());
    }
    if (blind && !changed_zlevel) { return collision_check_result::no_visibility; }

    // now check the area we're about to move into in 1 step, anything there
    // should force us to stop
    const vehicle_profile& profile = data.profile(turn_dir);
    tileray tdir = driven_veh.face;
    if (turn_dir != to_orientation(tdir.dir())) { tdir = profile.tdir; }
    const int speed = std::
        min(driven_veh.velocity + driven_veh.current_acceleration(), driven_veh.cruise_velocity);
    const int speed_tps = speed / CMPS_PER_TPS;
    std::unordered_set<point> collision_zone;
    tdir.advance();
    point offset(tdir.dx(), tdir.dy());
    for (point p : profile.occupied_zone) { collision_zone.insert(p + offset); }
    for (point p : collision_zone) {
        if (!check_drivable(data.adjust_z(veh_pos + p))) {
            return collision_check_result::close_obstacle;
        }
    }

    // finally check the area further ahead; we can still avoid those collisions by reducing speed
    collision_zone.clear();
    for (int i = 1; i < speed_tps; i++) {
        tdir.advance();
        offset += point(tdir.dx(), tdir.dy());
        for (point p : profile.collision_points) { collision_zone.insert(p + offset); }
    }
    for (point p : collision_zone) {
        const auto pt = data.adjust_z(veh_pos + p);
        const auto sight_pt = pt + eye_offset;
        const auto ovp = here.veh_at(sight_pt);
        const auto own_tile = ovp && &ovp->vehicle() == &driven_veh;
        if (!own_tile && !driver.sees(sight_pt)) { return collision_check_result::slow_down; }
        if (!check_drivable(pt)) { return collision_check_result::slow_down; }
    }
    return collision_check_result::ok;
}

void vehicle::autodrive_controller::reduce_speed() {
    const int MIN_SPEED_TPS = driven_veh.min_autodrive_speed;
    data.max_speed_tps = MIN_SPEED_TPS;
}

auto vehicle::autodrive_controller::compute_next_step() -> std::optional<navigation_step> {
    precompute_data();
    const int MIN_SPEED_TPS = driven_veh.min_autodrive_speed;
    const tripoint_abs_ms veh_pos = driven_veh.abs_ms_location();
    while (!data.path.empty() && data.path.back().pos != veh_pos) { data.path.pop_back(); }
    if (!data.path.empty() && data.path.back().target_speed_tps > data.max_speed_tps) {
        data.path.clear();
    }
    if (data.path.empty()) {
        auto new_path = compute_path(data.max_speed_tps);
        while (!new_path && data.max_speed_tps > MIN_SPEED_TPS) {
            // high speed didn't work, try a lower speed
            data.max_speed_tps /= 2;
            new_path = compute_path(data.max_speed_tps);
        }
        if (!new_path) { return std::nullopt; }
        data.path.swap(*new_path);
    }
    return data.path.back();
}


auto vehicle::get_debug_overlay_data() const
    -> std::vector<std::tuple<point_rel_ms, int, std::string>> {
    static const std::vector<std::string> debug_what = {"valid_position", "omt"};
    std::vector<std::tuple<point_rel_ms, int, std::string>> ret;

    const tripoint_abs_ms veh_pos = abs_ms_location();
    if (autodrive_local_target != tripoint_abs_ms::zero()) {
        ret.emplace_back((autodrive_local_target - veh_pos).xy(), catacurses::red, "T");
    }
    for (auto pt_elem : collision_check_points) {
        ret.emplace_back(pt_elem - veh_pos.xy(), catacurses::yellow, "C");
    }

    if (!active_autodrive_controller) { return ret; }
    const auto_navigation_data& data = active_autodrive_controller->get_data();

    const orientation dir = to_orientation(face.dir());
    for (const std::string& debug_str : debug_what) {
        if (debug_str == "profiles") {
            const vehicle_profile& profile = data.profile(dir);
            for (point p : profile.occupied_zone) {
                if (p.x == 0 && p.y == 0) {
                    ret.emplace_back(p, catacurses::cyan, to_string(dir));
                } else {
                    ret.emplace_back(p, catacurses::green, "x");
                }
            }
            for (point p : profile.collision_points) { ret.emplace_back(p, catacurses::red, "o"); }
        } else if (debug_str == "is_obstacle") {
            for (int dx = 0; dx < NAV_VIEW_SIZE_X; dx++) {
                for (int dy = 0; dy < NAV_VIEW_SIZE_Y; dy++) {
                    const bool obstacle = data.is_obstacle[dx][dy];
                    const int color = obstacle ? catacurses::red : catacurses::green;
                    const point pt = data.view_to_map.transform(point(dx, dy)) - veh_pos.raw().xy();
                    ret.emplace_back(pt, color, obstacle ? "o" : "x");
                }
            }
        } else if (debug_str == "valid_position") {
            const orientation tdir = data.nav_to_map.inverse().transform(dir);
            for (int dx = 0; dx < NAV_MAP_SIZE_X; dx++) {
                for (int dy = 0; dy < NAV_MAP_SIZE_Y; dy++) {
                    const point nav_pt(dx, dy);
                    const bool valid = data.valid_position(tdir, nav_pt);
                    const int color = valid ? catacurses::green : catacurses::red;
                    const point pt = data.nav_to_map.transform(nav_pt) - veh_pos.raw().xy();
                    ret.emplace_back(pt, color, to_string(dir));
                }
            }
        } else if (debug_str == "goal_zone") {
            std::unordered_map<point, bool> goal_map;
            for (const node_address& addr : data.goal_zone) {
                goal_map[addr.get_point()] |= data.nav_to_map.transform(addr.facing_dir) == dir;
            }
            for (const auto& entry : goal_map) {
                const point pt = data.nav_to_map.transform(entry.first) - veh_pos.raw().xy();
                const int color = entry.second ? catacurses::green : catacurses::yellow + 8;
                ret.emplace_back(pt, color, "g");
            }
        } else if (debug_str == "goal_points") {
            for (point p : data.goal_points) {
                const point pt = data.nav_to_map.transform(p) - veh_pos.raw().xy();
                ret.emplace_back(pt, catacurses::white, "G");
            }
        } else if (debug_str == "path") {
            for (const auto& step : data.path) {
                ret.emplace_back((step.pos - veh_pos).raw().xy(), 8 + catacurses::yellow,
                                 to_string(step.steering_dir));
            }
        } else if (debug_str == "omt") {
            const point offset = (project_to<coords::ms>(data.current_omt) - veh_pos).raw().xy();
            static const std::vector<point> corners =
                {point_zero, {0, OMT_SIZE - 1}, {OMT_SIZE - 1, 0}, {OMT_SIZE - 1, OMT_SIZE - 1}};
            for (point corner : corners) {
                ret.emplace_back(corner + offset, catacurses::cyan, "+");
            }
        }
    }
    return ret;
}

auto vehicle::do_autodrive(Character& driver) -> autodrive_result {
    if (!is_autodriving) { return autodrive_result::abort; }
    if (!player_in_control(driver) || skidding) {
        driver.add_msg_if_player(m_warning, _("You lose control as the vehicle starts skidding."));
        stop_autodriving(false);
        return autodrive_result::abort;
    }
    if (driver.is_avatar()) { g->refresh_player_visibility_cache_if_needed(); }
    const tripoint_abs_ms veh_pos = abs_ms_location();
    const tripoint_abs_omt veh_omt = project_to<coords::omt>(veh_pos);
    std::vector<tripoint_abs_omt>& omt_path = driver.omt_path;
    while (!omt_path.empty() && veh_omt.xy() == omt_path.back().xy()) { omt_path.pop_back(); }
    if (omt_path.empty()) {
        stop_autodriving(false);
        return autodrive_result::finished;
    }
    if (!active_autodrive_controller) {
        active_autodrive_controller = std::make_shared<autodrive_controller>(*this, driver);
    }
    if (&active_autodrive_controller->get_driver() != &driver) {
        debugmsg("Driver changed while auto-driving");
        stop_autodriving();
        return autodrive_result::abort;
    }
    active_autodrive_controller->check_safe_speed();
    std::optional<navigation_step> next_step = active_autodrive_controller->compute_next_step();
    if (!next_step) {
        // message handles pathfinding failure either due to obstacles or inability to see
        driver.add_msg_if_player(_("Can't see a path forward."));
        stop_autodriving(false);
        return autodrive_result::abort;
    }
    if (next_step->pos.xy() != veh_pos.xy()) {
        debugmsg("compute_next_step returned an invalid result");
        stop_autodriving();
        return autodrive_result::abort;
    }
    if (next_step->target_speed_tps == 0 && velocity == 0) {
        stop_autodriving(false);
        return autodrive_result::finished;
    }
    cruise_on = true;
    cruise_velocity = next_step->target_speed_tps * CMPS_PER_TPS;

    // check for collisions before we steer, since steering may end our turn
    // which would cause the vehicle to move and maybe crash
    switch (active_autodrive_controller->check_collision_zone(next_step->steering_dir)) {
        case collision_check_result::no_visibility:
            driver.add_msg_if_player(
                m_warning, _("You can't see anything in front of your vehicle!"));
            stop_autodriving();
            return autodrive_result::abort;
        case collision_check_result::close_obstacle:
            driver.add_msg_if_player(m_warning, _("You're about to crash into something!"));
            stop_autodriving(false);
            return autodrive_result::abort;
        case collision_check_result::slow_down:
            active_autodrive_controller->reduce_speed();
            if (cruise_velocity > CMPS_PER_TPS) { cruise_velocity = CMPS_PER_TPS; }
            break;
        case collision_check_result::ok:
            break;
    }

    int turn_delta = orientation_diff(next_step->steering_dir, to_orientation(turn_dir));
    // pldrive() does not handle steering multiple times in one call correctly
    // call it multiple times, matching how a player controls the vehicle
    for (int i = 0; i < std::abs(turn_delta); i++) {
        if (driver.moves <= 0) {
            // we couldn't steer as many times as we wanted to but there's
            // nothing we can do about it now, hope we don't crash!
            break;
        }
        pldrive(driver, tripoint_rel_veh{signum(turn_delta), 0, 0});
    }
    // Don't do anything else below; the driver's turn may be over (moves <= 0) so
    // any extra actions would be "cheating".

    return autodrive_result::ok;
}

void vehicle::stop_autodriving(bool apply_brakes) {
    if (!is_autodriving && !is_patrolling && !is_following) { return; }
    if (apply_brakes) {
        cruise_velocity = 0;
        cruise_on = true;
    }
    is_autodriving = false;
    is_patrolling = false;
    is_following = false;
    autopilot_on = false;
    autodrive_local_target = tripoint_abs_ms::zero();
    collision_check_points.clear();
    active_autodrive_controller.reset();
}
