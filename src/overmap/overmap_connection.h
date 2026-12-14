#pragma once

#include "omdata.h"
#include "type_id.h"
#include "weighted_list.h"

#include <cstddef>
#include <list>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

class JsonObject;
class JsonIn;
struct overmap_location;

enum class overmap_connection_layout { city, p2p, last };

template <> struct enum_traits<overmap_connection_layout> {
    static constexpr overmap_connection_layout last = overmap_connection_layout::last;
};

class overmap_connection {
public:
    class subtype {
        friend overmap_connection;

    public:
        enum class flag { orthogonal };

    public:
        oter_type_str_id terrain;

        int basic_cost = 0;

        int weight = 1;

        auto allows_terrain(const oter_id& oter) const -> bool;
        auto allows_turns() const -> bool { return terrain->is_linear(); }

        auto is_orthogonal() const -> bool { return flags.contains(flag::orthogonal); }

        void load(const JsonObject& jo);
        void deserialize(JsonIn& jsin);

    private:
        std::set<overmap_location_id> locations;
        std::set<flag> flags;
    };

public:
    overmap_connection() = default;
    overmap_connection(const overmap_connection& other);
    auto operator=(const overmap_connection& other) -> overmap_connection&;

    overmap_connection(overmap_connection&& other) noexcept;
    auto operator=(overmap_connection&& other) noexcept -> overmap_connection&;

    /// The subtype to lay on `ground`, or nullptr when none fits. Picks by weight with `randi`
    /// among the subtypes with the lowest cost. The default 0 picks the first of them.
    auto pick_subtype_for(const oter_id& ground, unsigned int randi = 0) const -> const subtype*;
    auto can_start_at(const oter_id& ground) const -> bool;
    auto has(const oter_id& oter) const -> bool;

    auto get_layout() const -> const overmap_connection_layout& { return layout; }

    void load(const JsonObject& jo, const std::string& src);
    void check() const;
    void finalize();

public:
    overmap_connection_id id;
    bool was_loaded = false;

    oter_type_str_id default_terrain;

private:
    overmap_connection_layout layout;
    std::vector<subtype> subtypes;
    /// The indexes in @ref subtypes of the lowest-cost subtypes for each ground, with weights.
    mutable std::unordered_map<oter_id, weighted_int_list<std::size_t>> cached_subtypes;
    mutable std::mutex mutex;
};

namespace overmap_connections {

auto guess_for(const oter_type_id& oter) -> overmap_connection_id;
auto guess_for(const oter_id& oter) -> overmap_connection_id;

} // namespace overmap_connections
