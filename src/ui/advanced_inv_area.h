#pragma once

#include "math/coordinates.h"
#include "units/units.h"

#include <array>
#include <list>
#include <string>
#include <vector>

enum aim_location : char {
    AIM_INVENTORY = 0,
    AIM_SOUTHWEST,
    AIM_SOUTH,
    AIM_SOUTHEAST,
    AIM_WEST,
    AIM_CENTER,
    AIM_EAST,
    AIM_NORTHWEST,
    AIM_NORTH,
    AIM_NORTHEAST,
    AIM_ABOVE,
    AIM_BELOW,
    AIM_DRAGGED,
    AIM_ALL,
    AIM_CONTAINER,
    AIM_WORN,
    NUM_AIM_LOCATIONS,
    // only useful for AIM_ALL
    AIM_AROUND_BEGIN = AIM_SOUTHWEST,
    AIM_AROUND_END = AIM_NORTHEAST
};

class advanced_inv_listitem;
class item;
class vehicle;

/**
 * Defines the source of item stacks.
 */
class advanced_inv_area {
public:
    // roll our own, to handle moving stacks better
    using itemstack = std::vector<std::list<item*>>;

    const aim_location id;
    // Used for the small overview 3x3 grid
    point hscreen = point_zero;
    // relative (to the player) position of the map point
    tripoint_rel_ms off;
    /** Long name, displayed, translated */
    const std::string name = "fake";
    /** Shorter name (2 letters) */
    // FK in my coffee
    const std::string shortname = "FK";
    // bubble position of the map point.
    tripoint_bub_ms pos;
    /** Can we put items there? Only checks if location is valid, not if
        selected container in pane is. For full check use canputitems() **/
    bool canputitemsloc = false;
    // vehicle pointer and cargo part index
    vehicle* veh = nullptr;
    int vstor = 0;
    // description, e.g. vehicle name, label, or terrain
    std::array<std::string, 2> desc;
    // flags, e.g. FIRE, TRAP, WATER
    std::string flags;
    // total volume and weight of items currently there
    units::volume volume;
    units::mass weight;
    // maximal count / volume of items there.
    int max_size = 0;
    // appears as part of the legend at the top right
    const std::string minimapname;
    // user commant that corresponds to this location
    const std::string actionname;
    // used for isometric view
    const aim_location relative_location;

    advanced_inv_area(aim_location id): id(id), relative_location(id) {}
    advanced_inv_area(
        aim_location id, point hscreen, tripoint_rel_ms off, const std::string& name,
        const std::string& shortname, std::string minimapname, std::string actionname,
        aim_location relative_location);

    void init();

    template <typename T> auto i_stacked(T items) -> advanced_inv_area::itemstack;
    // if you want vehicle cargo, specify so via `in_vehicle'
    auto free_volume(bool in_vehicle = false) const -> units::volume;
    auto get_item_count() const -> int;
    // Other area is actually the same item source, e.g. dragged vehicle to the south and AIM_SOUTH
    auto is_same(const advanced_inv_area& other) const -> bool;
    // does _not_ check vehicle storage, do that with `can_store_in_vehicle()' below
    auto canputitems(const advanced_inv_listitem* advitem = nullptr) -> bool;
    // if you want vehicle cargo, specify so via `in_vehicle'
    auto get_container(bool in_vehicle = false) -> item*;
    void set_container(const advanced_inv_listitem* advitem);
    auto is_container_valid(const item* it) const -> bool;
    void set_container_position();
    auto can_store_in_vehicle() const -> bool {
        // disallow for non-valid vehicle locations
        if (id > AIM_DRAGGED || id < AIM_SOUTHWEST) { return false; }
        return veh != nullptr && vstor >= 0;
    }
};
