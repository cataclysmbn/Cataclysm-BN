#include "npc/speech.h"

#include "math/rng.h"
#include "utils/json.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>
#include <vector>

static std::map<std::string, std::vector<SpeechBubble>> speech;

static SpeechBubble nullSpeech = {no_translation("INVALID SPEECH"), 0};

void load_speech(const JsonObject& jo) {
    translation sound;
    jo.read("sound", sound);
    const int volume = jo.get_int("volume");
    for (const std::string& label : jo.get_tags("speaker")) {
        speech[label].emplace_back(SpeechBubble{sound, volume});
    }
}

void reset_speech() { speech.clear(); }

auto get_speech(const std::string& label) -> const SpeechBubble& {
    const std::map<std::string, std::vector<SpeechBubble>>::iterator speech_type = speech.find(
        label);

    if (speech_type == speech.end() || speech_type->second.empty()) {
        // Bad lookup, return a fake sound, also warn?
        return nullSpeech;
    }

    return random_entry_ref(speech_type->second);
}
