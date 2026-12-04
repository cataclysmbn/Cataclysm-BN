#pragma once

#include <memory>

class JsonIn;
class JsonOut;
class player_activity;

class activity_ptr {
private:
    std::unique_ptr<player_activity> act;

    /** This releases the activity's memory if it's still active, it will now manage it's own memory
     */
    void check_active();

public:
    activity_ptr();
    activity_ptr(const activity_ptr&) = delete;
    activity_ptr(activity_ptr&&) noexcept;
    activity_ptr(std::unique_ptr<player_activity>&&);
    auto operator=(const activity_ptr&) -> activity_ptr& = delete;
    auto operator=(activity_ptr&&) noexcept -> activity_ptr&;
    auto operator=(std::unique_ptr<player_activity>&&) -> activity_ptr&;

    ~activity_ptr();

    auto get() const -> player_activity* { return act.get(); }

    explicit operator bool() const;

    auto operator*() const -> player_activity& { return *get(); }

    auto operator->() const -> player_activity* { return get(); }

    auto release() -> std::unique_ptr<player_activity>;

    void serialize(JsonOut& json) const;
    void deserialize(JsonIn& jsin);
};
