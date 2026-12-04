#pragma once

#include "calendar.h"
#include "catalua_type_operators.h"
#include "color.h"
#include "enchantments/enchantment.h"
#include "enums.h"
#include "flat_set.h"
#include "game/bodypart.h"
#include "translations.h"
#include "type_id.h"
#include "units.h"

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class JsonIn;
class JsonObject;
class JsonOut;
class Character;
class player;
class lua_bionic_callback_actor;

enum class character_stat : char;

void draw_perk_menu(Character& player);

class perk {
public:
    perk() = default;
    ~perk() = default;

    static void load_perks(const JsonObject& jo, const std::string& src);

    void load(const JsonObject& jo, const std::string& src);

    static void finalize_all();

    void finalize();

    static void check_consistency();

    void check() const;

    static auto get_all() -> std::vector<perk>;

    static void reset();

    perk_id id;
    bool was_loaded = false;
    int points;

    auto is_hidden() const -> bool;
    auto get_name() const -> std::string;
    auto get_description() const -> std::string;
    auto get_category() const -> std::string;
    auto get_enchantments() const -> std::vector<enchantment>;

    // Needed for bindings
    auto operator==(const perk& rhs) const -> bool { return id == rhs.id; }
    auto operator<(const perk& rhs) const -> bool { return id < rhs.id; }

private:
    translation name;
    translation description;
    translation category;
    bool hidden;
    std::vector<enchantment> enchantments;

    void add_enchantment(enchantment& ench);
};
