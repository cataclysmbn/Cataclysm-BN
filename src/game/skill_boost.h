#pragma once

#include "utils/string_id.h"

#include <optional>
#include <string>
#include <vector>

class JsonObject;
template <typename T> class generic_factory;

class skill_boost {
public:
    skill_boost() = default;

    auto stat() const -> std::string;
    auto skills() const -> const std::vector<std::string>&;
    auto calc_bonus(int skill_total) const -> float;

    static void load_boost(const JsonObject& jo, const std::string& src);
    static void reset();

    static auto get_all() -> const std::vector<skill_boost>&;
    static auto get(const std::string& stat_str) -> std::optional<skill_boost>;

private:
    friend class generic_factory<skill_boost>;
    string_id<skill_boost> id;
    bool was_loaded = false;
    std::vector<std::string> _skills;
    int _offset = 0;
    float _power = 0.0f;

    void load(const JsonObject& jo, const std::string& src);
};
