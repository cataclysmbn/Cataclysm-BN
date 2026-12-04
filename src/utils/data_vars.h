#pragma once

#include "utils/data_vars_cvt.h"

#include <map>
#include <string>

namespace data_vars {

template <typename T> using type_converter_t = typename type_converter<T>::type;

static const std::string TINT_COLOR_VAR_NAME("tint_color");
static const std::string TINT_COLOR_FG_VAR_NAME("tint_color_fg");
static const std::string TINT_COLOR_BG_VAR_NAME("tint_color_bg");

class data_set {
public:
    using storage = std::map<std::string, std::string>;
    using key_type = storage::key_type;
    using value_type = storage::value_type;
    using mapped_type = storage::mapped_type;
    using iterator = storage::iterator;
    using const_iterator = storage::const_iterator;

    template <typename Value, typename Conv = type_converter_t<Value>>
    auto try_get(const std::string& key, Value& out_val, const Conv& converter = {}) const -> bool
        requires detail::has_converter_from_str<Conv, Value>
    {
        const auto it = _data.find(key);
        if (it == _data.end()) { return false; }
        return converter(it->second, out_val);
    }

    template <typename Value, typename Conv = type_converter_t<Value>>
    auto get(const std::string& key, const Value& default_value = {}, const Conv& converter = {})
        const -> Value
        requires detail::has_converter_from_str<Conv, Value>
    {
        Value val;
        if (!data_set::try_get<Value>(key, val, converter)) { return default_value; }
        return val;
    }

    template <typename Value, typename Conv = type_converter_t<Value>>
    void set(const key_type& name, const Value& value, const Conv& converter = {})
        requires detail::has_converter_to_str<Conv, Value>
    {
        std::string str;
        if (!converter(value, str)) {
            throw std::runtime_error("failed to convert value to string");
        }
        _data[name] = str;
    }

    auto try_get(const std::string& key, mapped_type& out_val) const -> bool {
        const auto it = _data.find(key);
        if (it == _data.end()) { return false; }
        out_val = it->second;
        return true;
    }

    auto get(const std::string& key, const mapped_type& default_value = {}) const -> mapped_type {
        std::string val;
        if (!try_get(key, val)) { return default_value; }
        return val;
    }

    void set(const key_type& name, const mapped_type& value) { _data[name] = value; }

    auto get(const std::string& key, const char* default_value) const -> std::string {
        std::string val;
        if (!try_get(key, val)) { return default_value; }
        return val;
    }

    void set(const key_type& name, const char* value) { _data[name] = std::string{value}; }

    void merge(const data_set& other, bool skip_existing = false) {
        for (const auto& [key, value] : other) {
            if (skip_existing && contains(key)) { continue; }
            set(key, value);
        }
    }

    auto operator==(const data_set& other) const -> bool { return (_data) == other._data; }
    auto operator[](const key_type& name) -> mapped_type& { return _data[name]; }

    auto empty() const -> bool { return _data.empty(); }
    auto contains(const key_type& key) const -> bool { return _data.contains(key); }
    auto begin() -> iterator { return _data.begin(); }
    auto begin() const -> const_iterator { return _data.begin(); }
    auto end() -> iterator { return _data.end(); }
    auto end() const -> const_iterator { return _data.end(); }
    auto find(const key_type& key) -> iterator { return _data.find(key); }
    auto find(const key_type& key) const -> const_iterator { return _data.find(key); }

    void clear() { _data.clear(); }
    void erase(const key_type& name) { _data.erase(name); }
    void erase(const iterator it) { _data.erase(it); }
    /// Erases data var colors, this is universal enough that it was included
    void erase_color_vars() {
        _data.erase(TINT_COLOR_FG_VAR_NAME);
        _data.erase(TINT_COLOR_BG_VAR_NAME);
        _data.erase(TINT_COLOR_VAR_NAME);
    }

private:
    storage _data;
};

} // namespace data_vars
