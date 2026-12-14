#include "replay/replay.h"

#include "calendar.h"
#include "cursesport.h"
#include "debug.h"
#include "get_version.h"
#include "input.h"
#include "json.h"
#include "language.h"
#include "messages.h"
#include "options.h"
#include "output.h"
#include "preload_config.h"
#include "rng.h"
#include "translations.h"
#include "utils/path_info.h"
#include "utils/string_formatter.h"

#include <algorithm>
#include <chrono>
#include <climits>
#include <exception>
#include <expected>
#include <fstream>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace fs = std::filesystem;

namespace replay {
namespace {

#if defined(TILES)
constexpr auto client = "tiles";
#else
constexpr auto client = "curses";
#endif

enum class mode { off, recording, playing };

/// Line 1 of `replay.jsonl`. Playback loads `world`, seeds the main engine with `seed` and needs a
/// terminal of `width` x `height`. `client` is "curses" or "tiles".
/// `version` and `language` name the build and the language of the recording.
struct header {
    std::string world;
    int seed = 0;
    int width = 0;
    int height = 0;
    std::string client;
    std::string version;
    std::string language;
};

/// A line of `replay.jsonl` after the header: an input, or a value when `value` is set.
struct record {
    int turn = 0;
    int rng = 0;
    int ms = 0;
    input_event event{};
    std::optional<int> value{};
};

struct session {
    /// The mode that `start()` begins.
    mode requested = mode::off;
    mode active = mode::off;
    header head;
    std::ofstream out;
    std::ifstream in;
    /// The lines read in playback or written in recording. The header is line 1.
    int line = 0;
    /// During playback, the recorded version and language that differ from this game.
    std::string notes;
};

/// The session of this process. `record_to()` or `play_from()` sets it up, `start()` starts it.
auto state = session{};

/// The game language and the C++ locale. Menus sort by translated name in the locale's order.
auto language() -> std::string { return get_language().id + " " + std::locale().name(); }

/// Stops the session, then shows a debug message with the line number and `message`. The message
/// also names the recorded version and language when they differ from this game.
auto fail(const std::string& message) -> void {
    const auto what =
        state.active == mode::recording ? "Recording stopped after" : "Replay stopped at";
    // Stop before the message box opens, because the box reads a key from the player.
    const auto line = state.line;
    stop();
    debugmsg("%s line %d of replay.jsonl: %s%s", what, line, message, state.notes);
}

/// Writes one line of `replay.jsonl`: a JSON object with the members that `members` writes. Stops
/// the recording when the write fails.
auto write(const auto& members) -> void {
    auto json = JsonOut(state.out);
    json.start_object();
    members(json);
    json.end_object();
    state.out << '\n' << std::flush;
    // Stop at the first failed write. Another JsonOut on the stream would throw std::bad_cast.
    if (!state.out) {
        fail("cannot write the file");
        return;
    }
    ++state.line;
}

/// Whether the terminal has the recorded size. Stops the session when it has another size: menus
/// page by the terminal size, so the same keys can pick other entries.
auto same_size() -> bool {
    if (TERMX == state.head.width && TERMY == state.head.height) { return true; }
    fail(string_format(
        "the terminal is %dx%d, the recording is %dx%d", TERMX, TERMY, state.head.width,
        state.head.height));
    return false;
}

/// The next record during playback. Nothing when playback is off, has ended or stopped at a
/// malformed line.
auto next() -> std::optional<record> {
    if (state.active != mode::playing) { return std::nullopt; }
    auto text = std::string{};
    if (!std::getline(state.in, text)) {
        add_msg(_("The replay has ended."));
        stop();
        return std::nullopt;
    }
    ++state.line;
    try {
        auto stream = std::istringstream(text);
        auto jsin = JsonIn(stream);
        const auto json = jsin.get_object();
        json.allow_omitted_members();
        if (json.has_member("value")) { return record{.value = json.get_int("value")}; }
        auto result = record{
            .turn = json.get_int("turn"), .rng = json.get_int("rng"), .ms = json.get_int("ms")};
        result.event.type = static_cast<input_event_t>(json.get_int("type"));
        result.event.modifiers = json.get_int_array("modifiers");
        result.event.sequence = json.get_int_array("sequence");
        result.event.mouse_pos = point(json.get_int("x"), json.get_int("y"));
        result.event.text = json.get_string("text");
        result.event.edit = json.get_string("edit");
        result.event.edit_refresh = json.get_bool("edit_refresh");
        return result;
    } catch (const JsonError& err) {
        fail(err.what());
        return std::nullopt;
    }
}

} // namespace

auto record_to(const fs::path& dir, const std::string& world) -> std::expected<void, std::string> {
    if (world.empty()) { return std::unexpected("--record needs --world"); }
    const auto world_dir = fs::path(PATH_INFO::savedir()) / world;
    try {
        if (fs::exists(dir)) { return std::unexpected(dir.string() + " already exists"); }
        if (!fs::exists(world_dir)) { return std::unexpected("no world named " + world); }
        // A copy into its own directory goes on until the path is too long.
        for (const auto& from : {world_dir, fs::path(PATH_INFO::config_dir())}) {
            const auto relative =
                fs::weakly_canonical(fs::absolute(dir))
                    .lexically_relative(fs::weakly_canonical(from));
            if (!relative.empty() && *relative.begin() != "..") {
                return std::unexpected(dir.string() + " is inside " + from.string());
            }
        }
    } catch (const std::exception& err) { return std::unexpected(err.what()); }
    try {
        fs::create_directories(dir / "world");
        fs::copy(world_dir, dir / "world" / world, fs::copy_options::recursive);
        fs::copy(PATH_INFO::config_dir(), dir / "config", fs::copy_options::recursive);
        // --optionfile and --autopickupfile can name other files than the ones in the directory.
        const auto copy_config = [&](const fs::path& from, const std::string& name) {
            fs::remove(dir / "config" / name);
            if (fs::exists(from)) { fs::copy_file(from, dir / "config" / name); }
        };
        copy_config(PATH_INFO::options(), "options.json");
        copy_config(PATH_INFO::autopickup(), "auto_pickup.json");
        state.out.open(dir / "replay.jsonl");
        if (!state.out.is_open()) { throw std::runtime_error("cannot write " + dir.string()); }
    } catch (const std::exception& err) {
        auto error = std::error_code{};
        fs::remove_all(dir, error);
        return std::unexpected(err.what());
    }
    state.requested = mode::recording;
    state.head.world = world;
    return {};
}

auto play_from(const fs::path& dir) -> std::expected<std::string, std::string> {
    auto play_dir = dir / "play";
    try {
        auto in = std::ifstream(dir / "replay.jsonl");
        auto text = std::string{};
        if (!std::getline(in, text)) { return std::unexpected("no replay in " + dir.string()); }
        auto stream = std::istringstream(text);
        auto jsin = JsonIn(stream);
        const auto head = jsin.get_object();
        head.allow_omitted_members();
        state.head = {
            .world = head.get_string("world"),
            .seed = head.get_int("seed"),
            .width = head.get_int("width"),
            .height = head.get_int("height"),
            .client = head.get_string("client"),
            .version = head.get_string("version", ""),
            .language = head.get_string("language", ""),
        };
        state.in = std::move(in);
        state.line = 1;
        for (auto index = 1; !fs::create_directory(play_dir); ++index) {
            play_dir = dir / ("play-" + std::to_string(index));
        }
        fs::copy(dir / "world", play_dir / "world", fs::copy_options::recursive);
        fs::copy(dir / "config", play_dir / "config", fs::copy_options::recursive);
    } catch (const std::exception& err) { return std::unexpected(err.what()); }
    PATH_INFO::set_savedir((play_dir / "world").string() + "/");
    PATH_INFO::set_config_dir((play_dir / "config").string() + "/");
    PATH_INFO::set_memorialdir((play_dir / "memorial").string() + "/");
    PATH_INFO::set_graveyarddir((play_dir / "graveyard").string() + "/");
    state.requested = mode::playing;
    return state.head.world;
}

auto apply_terminal_size() -> void {
    if (state.requested != mode::playing) { return; }
    get_options().get_option("TERMINAL_X").setValue(state.head.width);
    get_options().get_option("TERMINAL_Y").setValue(state.head.height);
    // Fullscreen and scaling would give the window another terminal size.
    get_options().get_option("FULLSCREEN").setValue("no");
    get_options().get_option("SCALING_FACTOR").setValue("1");
}

auto start() -> void {
    state.notes.clear();
    state.active = state.requested;
    if (state.active == mode::off) { return; }
    if (state.active == mode::recording) {
        state.head.seed = rng(1, INT_MAX);
        state.head.width = TERMX;
        state.head.height = TERMY;
        state.head.client = client;
        state.head.version = getVersionString();
        state.head.language = language();
        write([](JsonOut& json) {
            json.member("world", state.head.world);
            json.member("seed", state.head.seed);
            json.member("width", state.head.width);
            json.member("height", state.head.height);
            json.member("client", state.head.client);
            json.member("version", state.head.version);
            json.member("language", state.head.language);
        });
        // fail() stopped the recording at the header. Skip the seed and the CPU light.
        if (state.active == mode::off) { return; }
    } else {
        // A recording made before the header had the version and the language has empty values.
        // Skip them.
        if (!state.head.version.empty() && state.head.version != getVersionString()) {
            state.notes += string_format(
                " (recorded with version %s, this is %s)", state.head.version, getVersionString());
        }
        if (!state.head.language.empty() && state.head.language != language()) {
            state.notes += string_format(
                " (recorded with language %s, this is %s)", state.head.language, language());
        }
    }
    rng_set_engine_seed(state.head.seed);
    // Light the map on the CPU. GPU light and sight can be a little different, and the machine
    // that plays back can have another GPU or none.
    preload_config::override_compute_accel(preload_config::compute_accel::cpu);
}

auto stop() -> void {
    preload_config::override_compute_accel(std::nullopt);
    state.requested = mode::off;
    state.active = mode::off;
    state.out.close();
    state.in.close();
    state.line = 0;
}

auto paused(const std::function<auto()->void>& ask) -> void {
    const auto active = std::exchange(state.active, mode::off);
    ask();
    state.active = active;
}

auto active() -> bool { return state.active != mode::off; }

auto input(const std::function<auto()->input_event>& read_client) -> input_event {
    // Playback checks the size after next(), so that a stop names the line that could not play.
    if (state.active == mode::off || (state.active == mode::recording && !same_size())) {
        return read_client();
    }
    // Playback compares the turn and the RNG before it reads the client.
    const auto turn = to_turn<int>(calendar::turn);
    const auto peek = static_cast<int>(rng_peek());
    if (state.active == mode::recording) {
        using clock = std::chrono::steady_clock;
        const auto begin = clock::now();
        const auto event = read_client();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - begin);
        // The player resized the terminal during this read. The game acts on the input at the new
        // size.
        if (!same_size()) { return event; }
        auto mouse = event.mouse_pos;
#if defined(TILES)
        // SDL gives window pixels. Playback uses the same number of cells at 1x.
        const auto scale = get_scaling_factor();
        if (event.type == input_event_t::mouse && scale > 1) { mouse = mouse / scale; }
#endif
        write([&](JsonOut& json) {
            json.member("turn", turn);
            json.member("rng", peek);
            json.member("ms", static_cast<int>(ms.count()));
            json.member("type", static_cast<int>(event.type));
            json.member("modifiers", event.modifiers);
            json.member("sequence", event.sequence);
            json.member("x", mouse.x);
            json.member("y", mouse.y);
            json.member("text", event.text);
            json.member("edit", event.edit);
            json.member("edit_refresh", event.edit_refresh);
        });
        return event;
    }
    auto recorded = next();
    auto skipped_ms = 0;
    // Tiles polls with a timeout where curses blocks. A blocking read never gives a timeout, and a
    // timeout there makes the player wait a turn. Wait as long as the skipped timeouts did.
    while (recorded && !recorded->value && recorded->event.type == input_event_t::timeout
           && inp_mngr.get_timeout() < 0) {
        skipped_ms += recorded->ms;
        recorded = next();
    }
    if (!recorded || !same_size()) { return read_client(); }
    if (recorded->value) {
        fail("a value was recorded here");
        return read_client();
    }
    if (recorded->turn != turn || recorded->rng != peek) {
        fail(string_format(
            "expected turn %d and RNG %d, the game is at turn %d and RNG %d", recorded->turn,
            recorded->rng, turn, peek));
        return read_client();
    }
    if (recorded->event.type == input_event_t::mouse && state.head.client != client) {
        fail(string_format("cannot play mouse input from %s in %s", state.head.client, client));
        return read_client();
    }
    // Wait as long as the player did, so that playback has the speed of the recording.
    const auto timeout = inp_mngr.get_timeout();
    inp_mngr.set_timeout(std::max(recorded->ms + skipped_ms, 0));
    read_client();
    inp_mngr.set_timeout(timeout);
    // The player resized the terminal during the wait.
    if (!same_size()) { return read_client(); }
    return recorded->event;
}

auto value(const int measured) -> int {
    if (state.active == mode::recording) {
        write([&](JsonOut& json) { json.member("value", measured); });
        return measured;
    }
    const auto recorded = next();
    if (!recorded) { return measured; }
    if (!recorded->value) {
        fail("an input was recorded here");
        return measured;
    }
    return *recorded->value;
}

} // namespace replay
