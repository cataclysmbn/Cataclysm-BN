#pragma once

#include <deque>
#include <string>

namespace cata {

constexpr size_t DEFAULT_LUA_LOG_CAPACITY = 100;

enum class LuaLogLevel {
    Input,
    Info,
    Warn,
    Error,
    DebugMsg,
};

struct lua_log_msg {
    LuaLogLevel level;
    std::string text;
};

class lua_log_handler {
public:
    lua_log_handler();
    ~lua_log_handler() = default;

    void set_log_capacity(size_t lines);

    void add(LuaLogLevel level, std::string&& text);

    void clear();

    auto get_entries() const -> const std::deque<lua_log_msg>& { return entries; }

private:
    std::deque<lua_log_msg> entries;
    size_t capacity = 0;
};

auto get_lua_log_instance() -> lua_log_handler&;

} // namespace cata
