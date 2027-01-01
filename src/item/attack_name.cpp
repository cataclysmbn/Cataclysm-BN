#include "item/attack_name.h"

#include "itype.h"
#include "translations.h"

#include <map>

namespace {

/// Names of the attack IDs that the base game or many weapons use.
/// These weapons do not need a name in JSON.
/// If only one weapon of a mod uses an ID, give that attack a "name" in JSON instead.
/// "BAYONET" is here because item::get_attacks() makes this attack.
auto default_attack_names() -> const std::map<std::string, translation>& {
    static const auto names = std::map<std::string, translation>{
        {"BASH", to_translation("weapon attack", "Bash")},
        {"BASH_NEAR", to_translation("weapon attack", "Close bash")},
        {"BASH_REACH", to_translation("weapon attack", "Reach bash")},
        {"BAYONET", to_translation("weapon attack", "Bayonet")},
        {"CUT", to_translation("weapon attack", "Cut")},
        {"CUT_REACH", to_translation("weapon attack", "Reach cut")},
        {"SLASH", to_translation("weapon attack", "Slash")},
        {"STAB", to_translation("weapon attack", "Stab")},
        {"STRIKE", to_translation("weapon attack", "Strike")},
        {"THRUST", to_translation("weapon attack", "Thrust")},
        {"THRUST_REACH", to_translation("weapon attack", "Reach thrust")},
    };
    return names;
}

} // namespace

auto attack_name(const std::string& attack_id, const attack_statblock& attack) -> std::string {
    if (!attack.name.empty()) { return attack.name.translated(); }
    if (attack_id == "DEFAULT") { return {}; }
    const auto& names = default_attack_names();
    const auto found = names.find(attack_id);
    return found != names.end() ? found->second.translated() : attack_id;
}
