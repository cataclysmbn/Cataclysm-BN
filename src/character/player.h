#pragma once

#include "character/character.h"
#include "utils/enums.h"

#include <string>

class JsonIn;
class JsonObject;
class JsonOut;


class player: public Character {
public:
    player();
    player(const player&) = delete;
    player(player&&) noexcept;
    ~player() override;
    auto operator=(const player&) -> player& = delete;
    auto operator=(player&&) noexcept -> player&;

    auto is_player() const -> bool override { return true; }
    auto as_player() -> player* override { return this; }
    auto as_player() const -> const player* override { return this; }

    auto is_npc() const -> bool override {
        return false; // Overloaded for NPCs in npc.h
    }

    void setpos(const tripoint_bub_ms& p) override;
    void setpos(const tripoint_abs_ms& p) override;

    // populate variables, inventory items, and misc from json object
    virtual void deserialize(JsonIn& jsin) = 0;

    // by default save all contained info
    virtual void serialize(JsonOut& jsout) const = 0;

    // ---------------VALUES-----------------

    // Need to figure out what exactly this one does
    bool manual_examine = false;

    // Save favorite ammo location
    // TODO: move to avatar
    safe_reference<item> ammo_location;

    // message related stuff
    using Character::add_msg_if_player;
    void add_msg_if_player(const std::string& msg) const override;
    void add_msg_if_player(
        const game_message_params& params, const std::string& msg) const override;
    using Character::add_msg_player_or_npc;
    void add_msg_player_or_npc(
        const std::string& player_msg, const std::string& npc_str) const override;
    void add_msg_player_or_npc(
        const game_message_params& params, const std::string& player_msg,
        const std::string& npc_msg) const override;
    using Character::add_msg_player_or_say;
    void add_msg_player_or_say(
        const std::string& player_msg, const std::string& npc_speech) const override;
    void add_msg_player_or_say(
        const game_message_params& params, const std::string& player_msg,
        const std::string& npc_speech) const override;

    using Character::query_yn;
    auto query_yn(const std::string& mes) const -> bool override;

protected:
    void store(JsonOut& json) const;
    void load(const JsonObject& data);
};
