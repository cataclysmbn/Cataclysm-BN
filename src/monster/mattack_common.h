#pragma once

#include "utils/clone_ptr.h"
#include "utils/type_id.h"

#include <memory>
#include <string>
#include <utility>

class JsonObject;
class monster;

using mattack_id = std::string;
using mon_action_attack = bool (*)(monster*);

class mattack_actor {
protected:
    mattack_actor() = default;

public:
    mattack_actor(const mattack_id& new_id): id(new_id) {}

    mattack_id id;
    bool was_loaded = false;

    int cooldown = 0;

    void load(const JsonObject& jo, const std::string& src);

    virtual ~mattack_actor() = default;
    virtual auto call(monster&) const -> bool = 0;
    virtual auto clone() const -> std::unique_ptr<mattack_actor> = 0;
    virtual void load_internal(const JsonObject& jo, const std::string& src) = 0;
    virtual void finalize() {};
    virtual void check(const mtype_id& src) const {};
};

struct mtype_special_attack {
protected:
    // TODO: Remove friend
    friend struct mtype;
    cata::clone_ptr<mattack_actor> actor;

public:
    mtype_special_attack(const mattack_id& id, mon_action_attack f);
    mtype_special_attack(std::unique_ptr<mattack_actor> f): actor(std::move(f)) {}

    auto operator*() const -> const mattack_actor& { return *actor; }

    auto operator->() const -> const mattack_actor* { return actor.get(); }

    auto get() const -> const mattack_actor* { return actor.get(); }
};
