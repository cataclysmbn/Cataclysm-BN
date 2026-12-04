#pragma once

#include "catalua/catalua_type_operators.h"
#include "enchantments/enchantment.h"
#include "game/bodypart.h"
#include "game/calendar.h"
#include "ui/color.h"
#include "units/units.h"
#include "utils/enums.h"
#include "utils/flat_set.h"
#include "utils/translations.h"
#include "utils/type_id.h"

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
