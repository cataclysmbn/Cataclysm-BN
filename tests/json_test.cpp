#include "cached_options.h"
#include "cata_utility.h"
#include "catch/catch.hpp"
#include "debug.h"
#include "game/bodypart.h"
#include "json.h"
#include "type_id.h"
#include "utils/json_dom.h"
#include "utils/memory_stream.h"
#include "utils/string_formatter.h"

#include <list>
#include <sstream>
#include <utility>

template <typename T> static void test_serialization(const T& val, const std::string& s) {
    CAPTURE(val);
    {
        INFO("test_serialization");
        std::ostringstream os;
        JsonOut jsout(os);
        jsout.write(val);
        CHECK(os.str() == s);
    }
    {
        INFO("test_deserialization");
        std::istringstream is(s);
        JsonIn jsin(is);
        T read_val;
        CHECK(jsin.read(read_val));
        CHECK(val == read_val);
    }
}

TEST_CASE("serialize_vector", "[json]") {
    std::vector<std::string> c = {"foo", "bar"};
    test_serialization(c, R"(["foo","bar"])");
}

TEST_CASE("serialize_map", "[json]") {
    std::map<std::string, std::string> s_map = {{"foo", "foo_val"}, {"bar", "bar_val"}};
    test_serialization(s_map, R"({"bar":"bar_val","foo":"foo_val"})");
    std::map<mtype_id, std::string> string_id_map = {{mtype_id("foo"), "foo_val"}};
    test_serialization(string_id_map, R"({"foo":"foo_val"})");
    std::map<body_part, std::string> enum_map = {{bp_foot_l, "foo_val"}};
    test_serialization(enum_map, R"({"FOOT_L":"foo_val"})");
}

TEST_CASE("serialize_pair", "[json]") {
    std::pair<std::string, int> p = {"foo", 42};
    test_serialization(p, R"(["foo",42])");
}

TEST_CASE("serialize_sequences", "[json]") {
    std::vector<std::string> v = {"foo", "bar"};
    test_serialization(v, R"(["foo","bar"])");
    std::array<std::string, 2> a = {{"foo", "bar"}};
    test_serialization(a, R"(["foo","bar"])");
    std::list<std::string> l = {"foo", "bar"};
    test_serialization(l, R"(["foo","bar"])");
}

TEST_CASE("serialize_set", "[json]") {
    std::set<std::string> s_set = {"foo", "bar"};
    test_serialization(s_set, R"(["bar","foo"])");
    std::set<mtype_id> string_id_set = {mtype_id("foo")};
    test_serialization(string_id_set, R"(["foo"])");
    std::set<body_part> enum_set = {bp_foot_l};
    test_serialization(enum_set, string_format(R"([%d])", static_cast<int>(bp_foot_l)));
}

/// Reads text with `//` and `/* */` comments between tokens and a trailing comma in an array.
/// The string value "// not /* a comment" must stay unchanged.
/// The game reads data files through memory_istream, so the test reads the text through
/// std::istringstream and through memory_istream.
/// Each bad input ("[ /* unterminated", "[ / 1 ]", "[ /*/ 1 ]") must throw JsonError.
TEST_CASE("read_jsonc", "[json]") {
    const auto text = std::string(R"(// head
        { /* a */ "s": "// not /* a comment", "xs": [ 1, 2, ], // tail
          "n": 3, /* multi
          line **/ } // end without newline)");
    const auto check = [](std::istream& is) {
        auto jsin = JsonIn(is);
        auto jo = jsin.get_object();
        CHECK(jo.get_string("s") == "// not /* a comment");
        CHECK(jo.get_int_array("xs") == std::vector<int>{1, 2});
        CHECK(jo.get_int("n") == 3);
        jo.finish();
    };
    auto iss = std::istringstream(text);
    check(iss);
    auto mem = memory_istream(text);
    check(mem);

    for (const auto* bad : {"[ /* unterminated", "[ / 1 ]", "[ /*/ 1 ]"}) {
        auto bad_iss = std::istringstream(bad);
        CHECK_THROWS_AS(JsonIn(bad_iss).get_array(), JsonError);
        auto bad_mem = memory_istream(bad);
        CHECK_THROWS_AS(JsonIn(bad_mem).get_array(), JsonError);
    }
}

template <typename Matcher>
static void test_translation_text_style_check(Matcher&& matcher, const std::string& json) {
    std::istringstream iss(json);
    JsonIn jsin(iss);
    translation trans;
    const std::string dmsg = capture_debugmsg_during([&]() { jsin.read(trans); });
    CHECK_THAT(dmsg, matcher);
}

TEST_CASE("translation_text_style_check", "[json][translation][.]") {
    // this test case is mainly for checking the caret position.
    // the text style check itself is tested in the lit test of clang-tidy.
    restore_on_out_of_scope<error_log_format_t> restore_error_log_format(error_log_format);
    error_log_format = error_log_format_t::human_readable;

    // string, ascii
    test_translation_text_style_check(
        Catch::Equals(
            R"((json-error))"
            "\n"
            R"(Json error: <unknown source file>:1:5: insufficient spaces at this location.  2 required, but only 1 found.)"
            "\n"
            R"(    Suggested fix: insert " ")"
            "\n"
            R"(    At the following position (marked with caret))"
            "\n"
            R"()"
            "\n"
            R"("foo.)"
            "\n"
            R"(    ^)"
            "\n"
            R"(      bar.")"
            "\n"),
        R"("foo. bar.")"); // NOLINT(cata-text-style)
    // string, unicode
    test_translation_text_style_check(
        Catch::Equals(
            R"((json-error))"
            "\n"
            R"(Json error: <unknown source file>:1:8: insufficient spaces at this location.  2 required, but only 1 found.)"
            "\n"
            R"(    Suggested fix: insert " ")"
            "\n"
            R"(    At the following position (marked with caret))"
            "\n"
            R"()"
            "\n"
            R"("…foo.)"
            "\n"
            R"(       ^)"
            "\n"
            R"(         bar.")"
            "\n"),
        R"("…foo. bar.")"); // NOLINT(cata-text-style)
    // string, escape sequence
    test_translation_text_style_check(
        Catch::Equals(
            R"((json-error))"
            "\n"
            R"(Json error: <unknown source file>:1:11: insufficient spaces at this location.  2 required, but only 1 found.)"
            "\n"
            R"(    Suggested fix: insert " ")"
            "\n"
            R"(    At the following position (marked with caret))"
            "\n"
            R"()"
            "\n"
            R"("\u2026foo.)"
            "\n"
            R"(          ^)"
            "\n"
            R"(            bar.")"
            "\n"),
        R"("\u2026foo. bar.")"); // NOLINT(cata-text-style)
    // object, ascii
    test_translation_text_style_check(
        Catch::Equals(
            R"((json-error))"
            "\n"
            R"(Json error: <unknown source file>:1:13: insufficient spaces at this location.  2 required, but only 1 found.)"
            "\n"
            R"(    Suggested fix: insert " ")"
            "\n"
            R"(    At the following position (marked with caret))"
            "\n"
            R"()"
            "\n"
            R"({"str": "foo.)"
            "\n"
            R"(            ^)"
            "\n"
            R"(              bar."})"
            "\n"),
        R"({"str": "foo. bar."})"); // NOLINT(cata-text-style)
    // object, unicode
    test_translation_text_style_check(
        Catch::Equals(
            R"((json-error))"
            "\n"
            R"(Json error: <unknown source file>:1:16: insufficient spaces at this location.  2 required, but only 1 found.)"
            "\n"
            R"(    Suggested fix: insert " ")"
            "\n"
            R"(    At the following position (marked with caret))"
            "\n"
            R"()"
            "\n"
            R"({"str": "…foo.)"
            "\n"
            R"(               ^)"
            "\n"
            R"(                 bar."})"
            "\n"),
        R"({"str": "…foo. bar."})"); // NOLINT(cata-text-style)
    // object, escape sequence
    test_translation_text_style_check(
        Catch::Equals(
            R"((json-error))"
            "\n"
            R"(Json error: <unknown source file>:1:19: insufficient spaces at this location.  2 required, but only 1 found.)"
            "\n"
            R"(    Suggested fix: insert " ")"
            "\n"
            R"(    At the following position (marked with caret))"
            "\n"
            R"()"
            "\n"
            R"({"str": "\u2026foo.)"
            "\n"
            R"(                  ^)"
            "\n"
            R"(                    bar."})"
            "\n"),
        R"({"str": "\u2026foo. bar."})"); // NOLINT(cata-text-style)
}

TEST_CASE("translation_text_style_check_error_recovery", "[json][translation][.]") {
    restore_on_out_of_scope<error_log_format_t> restore_error_log_format(error_log_format);
    error_log_format = error_log_format_t::human_readable;

    SECTION("string") {
        const std::string json =
            R"([)"
            "\n"
            R"(  "foo. bar.",)"
            "\n" // NOLINT(cata-text-style)
            R"(  "foobar")"
            "\n"
            R"(])"
            "\n";
        std::istringstream iss(json);
        JsonIn jsin(iss);
        jsin.start_array();
        translation trans;
        const std::string dmsg = capture_debugmsg_during([&]() { jsin.read(trans); });
        // check that the correct debug message is shown
        CHECK_THAT(
            dmsg,
            Catch::Equals(
                R"((json-error))"
                "\n"
                R"(Json error: <unknown source file>:2:7: insufficient spaces at this location.  2 required, but only 1 found.)"
                "\n"
                R"(    Suggested fix: insert " ")"
                "\n"
                R"(    At the following position (marked with caret))"
                "\n"
                R"()"
                "\n"
                R"([)"
                "\n"
                R"(  "foo.)"
                "\n"
                R"(      ^)"
                "\n"
                R"(        bar.",)"
                "\n"
                R"(  "foobar")"
                "\n"
                R"(])"
                "\n"));
        // check that the stream is correctly restored to after the first string
        CHECK(jsin.get_string() == "foobar");
        CHECK(jsin.end_array());
    }

    SECTION("object") {
        const std::string json =
            R"([)"
            "\n"
            R"(  { "str": "foo. bar." },)"
            "\n" // NOLINT(cata-text-style)
            R"(  "foobar")"
            "\n"
            R"(])"
            "\n";
        std::istringstream iss(json);
        JsonIn jsin(iss);
        jsin.start_array();
        translation trans;
        const std::string dmsg = capture_debugmsg_during([&]() { jsin.read(trans); });
        // check that the correct debug message is shown
        CHECK_THAT(
            dmsg,
            Catch::Equals(
                R"((json-error))"
                "\n"
                R"(Json error: <unknown source file>:2:16: insufficient spaces at this location.  2 required, but only 1 found.)"
                "\n"
                R"(    Suggested fix: insert " ")"
                "\n"
                R"(    At the following position (marked with caret))"
                "\n"
                R"()"
                "\n"
                R"([)"
                "\n"
                R"(  { "str": "foo.)"
                "\n"
                R"(               ^)"
                "\n"
                R"(                 bar." },)"
                "\n"
                R"(  "foobar")"
                "\n"
                R"(])"
                "\n"));
        // check that the stream is correctly restored to after the first string
        CHECK(jsin.get_string() == "foobar");
        CHECK(jsin.end_array());
    }
}

static void test_get_string(const std::string& str, const std::string& json) {
    CAPTURE(json);
    std::istringstream iss(json);
    JsonIn jsin(iss);
    CHECK(jsin.get_string() == str);
}

template <typename Matcher>
static void test_get_string_throws_matches(Matcher&& matcher, const std::string& json) {
    CAPTURE(json);
    std::istringstream iss(json);
    JsonIn jsin(iss);
    CHECK_THROWS_MATCHES(jsin.get_string(), JsonError, matcher);
}

template <typename Matcher>
static void test_string_error_throws_matches(
    Matcher&& matcher, const std::string& json, const int offset) {
    CAPTURE(json);
    CAPTURE(offset);
    std::istringstream iss(json);
    JsonIn jsin(iss);
    CHECK_THROWS_MATCHES(jsin.string_error("<message>", offset), JsonError, matcher);
}

TEST_CASE("jsonin_get_string", "[json]") {
    restore_on_out_of_scope<error_log_format_t> restore_error_log_format(error_log_format);
    error_log_format = error_log_format_t::human_readable;

    // read plain text
    test_get_string("foo", R"("foo")");
    // ignore starting spaces
    test_get_string("bar", R"(  "bar")");
    // read unicode characters
    test_get_string("……", R"("……")");
    test_get_string("……", "\"\u2026\u2026\"");
    test_get_string("\xe2\x80\xa6", R"("…")");
    test_get_string("\u00A0", R"("\u00A0")");
    test_get_string("\u00A0", R"("\u00a0")");
    // read escaped unicode: a surrogate pair is one 4-byte UTF-8 character, "\u0000" a NUL byte
    test_get_string("…", R"("\u2026")");
    test_get_string("\xF0\x9F\x98\x80", R"("\ud83d\ude00")");
    test_get_string(std::string("a\0b", 3), R"("a\u0000b")");
    // read utf8 sequence
    test_get_string("…", "\"\xe2\x80\xa6\"");
    // read newline
    test_get_string("a\nb\nc", R"("a\nb\nc")");
    // read slash
    test_get_string("foo\\bar", R"("foo\\bar")");
    // read escaped characters
    // NOLINTNEXTLINE(cata-text-style)
    test_get_string("\"\\/\b\f\n\r\t\u2581", R"("\"\\\/\b\f\n\r\t\u2581")");

    // empty json
    test_get_string_throws_matches(
        Catch::Message(
            "Json error: <unknown source file>:EOF: couldn't find end of string, "
            "reached EOF."),
        std::string());
    // malformed strings: the error shows the yyjson message and points at the bad byte
    test_get_string_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:1: unexpected character, expected a JSON value)"
            "\n"
            R"()"
            "\n"
            R"(a)"
            "\n"
            R"(^)"
            "\n"
            R"( bc)"
            "\n"),
        R"(abc)");
    test_get_string_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:5: unexpected end of data)"
            "\n"
            R"()"
            "\n"
            R"("foo)"
            "\n"
            R"(    ^)"
            "\n"),
        R"("foo)");
    test_get_string_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:2: invalid escaped sequence in string)"
            "\n"
            R"()"
            "\n"
            R"("\)"
            "\n"
            R"( ^)"
            "\n"
            R"(  .")"
            "\n"),
        R"("\.")");
    test_get_string_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:2: invalid UTF-8 encoding in string)"
            "\n"
            R"()"
            "\n"
            "\"\x80\n"
            R"( ^)"
            "\n"
            R"(  ")"
            "\n"),
        "\"\x80\"");
    test_get_string_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:3: unexpected control character in string)"
            "\n"
            R"()"
            "\n"
            R"("a)"
            "\n"
            R"(  ^)"
            "\n"
            R"(")"
            "\n"),
        "\"a\n\"");
    const auto bad_strings = std::vector<std::pair<std::string, std::string>>{
        {R"(")", "1:2: unexpected end of data"},
        {R"("\)", "1:3: unexpected end of data"},
        {R"("\u12)", "1:6: unexpected end of data"},
        {R"("\uDEFG")", "1:2: invalid escaped sequence in string"},
        {R"("\ud800")", "1:2: no low surrogate in string"},
        {"\"\xFC\x80\"", "1:2: invalid UTF-8 encoding in string"},
        {"\"\xFD\x80\x80\x80\x80\x80\"", "1:2: invalid UTF-8 encoding in string"},
        {"\"\xFC\x80\x80\x80\x80\xC0\"", "1:2: invalid UTF-8 encoding in string"},
        {"\"b\r\"", "1:3: unexpected control character in string"}, // NOLINT(cata-text-style)
    };
    for (const auto& [json, error] : bad_strings) {
        CAPTURE(json);
        auto iss = std::istringstream(json);
        auto jsin = JsonIn(iss);
        CHECK_THROWS_WITH(
            jsin.get_string(), Catch::StartsWith("Json error: <unknown source file>:" + error));
    }

    // test throwing error after the given number of unicode characters
    // ascii
    test_string_error_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:1: <message>)"
            "\n"
            R"()"
            "\n"
            R"(")"
            "\n"
            R"(^)"
            "\n"
            R"( foobar")"
            "\n"),
        R"("foobar")", 0);
    test_string_error_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:4: <message>)"
            "\n"
            R"()"
            "\n"
            R"("foo)"
            "\n"
            R"(   ^)"
            "\n"
            R"(    bar")"
            "\n"),
        R"("foobar")", 3);
    // unicode
    test_string_error_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:4: <message>)"
            "\n"
            R"()"
            "\n"
            R"("foo)"
            "\n"
            R"(   ^)"
            "\n"
            R"(    …bar1")"
            "\n"),
        R"("foo…bar1")", 3);
    test_string_error_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:7: <message>)"
            "\n"
            R"()"
            "\n"
            R"("foo…)"
            "\n"
            R"(      ^)"
            "\n"
            R"(       bar2")"
            "\n"),
        R"("foo…bar2")", 4);
    test_string_error_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:8: <message>)"
            "\n"
            R"()"
            "\n"
            R"("foo…b)"
            "\n"
            R"(       ^)"
            "\n"
            R"(        ar3")"
            "\n"),
        R"("foo…bar3")", 5);
    // escape sequence
    test_string_error_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:11: <message>)"
            "\n"
            R"()"
            "\n"
            R"("foo\u2026b)"
            "\n"
            R"(          ^)"
            "\n"
            R"(           ar")"
            "\n"),
        R"("foo\u2026bar")", 5);
    test_string_error_throws_matches(
        Catch::Message(
            R"(Json error: <unknown source file>:1:7: <message>)"
            "\n"
            R"()"
            "\n"
            R"("foo\nb)"
            "\n"
            R"(      ^)"
            "\n"
            R"(       ar")"
            "\n"),
        R"("foo\nbar")", 5);
}

TEST_CASE("serialize_optional", "[json]") {
    SECTION("simple_empty_optional") {
        std::optional<int> o;
        test_serialization(o, "null");
    }
    SECTION("optional_of_int") {
        std::optional<int> o(7);
        test_serialization(o, "7");
    }
    SECTION("vector_of_empty_optional") {
        std::vector<std::optional<int>> v(3);
        test_serialization(v, "[null,null,null]");
    }
    SECTION("vector_of_optional_of_int") {
        std::vector<std::optional<int>> v{{1}, {2}, {3}};
        test_serialization(v, "[1,2,3]");
    }
}

// Float comparison woes
template <typename T>
    requires std::is_floating_point_v<T>
static auto approximatelyEqual(T a, T b, T eps, const unsigned ulps) -> bool {
    using limits = std::numeric_limits<T>;

    if (std::isnan(a) || std::isnan(b)) { return false; }

    if (std::signbit(a) != std::signbit(b)) { return false; }

    if (std::abs(a - b) <= ulps * limits::denorm_min()) { return true; }

    int min_exp, max_exp;
    T min_frac = std::frexp(a, &min_exp);
    T max_frac = std::frexp(b, &max_exp);
    if (min_exp > max_exp) {
        std::swap(min_frac, max_frac);
        std::swap(min_exp, max_exp);
    }

    const T min_frac2 = std::ldexp(min_frac, min_exp - max_exp);
    const T delta = std::abs(max_frac - min_frac2);

    return delta <= ulps * eps / 2;
}

template <typename T>
    requires std::is_integral_v<T>
constexpr static auto approximatelyEqual(T a, T b, T eps, const unsigned) -> bool {
    if (b > a) { std::swap(a, b); }
    return static_cast<T>(a - b) <= eps;
}

template <typename T> static void test_number_roundtrip(T val, T eps, int ulps) {
    T read_val;
    CAPTURE(val);
    {
        INFO("test_round_trip");
        std::ostringstream os;
        JsonOut jsout(os);
        jsout.write(val);
        const auto repr = os.str();
        CAPTURE(repr);

        std::istringstream is(repr);
        JsonIn jsin(is);
        CHECK(jsin.read(read_val));
        CAPTURE(read_val);
        double delta = read_val - val;
        CAPTURE(delta);
        bool flag = approximatelyEqual(val, read_val, eps, ulps);
        if (!flag) {
            CAPTURE(val);
            std::istringstream is2(repr);
            JsonIn jsin2(is2);
            jsin2.read(read_val);
        }
        CHECK(flag);
    }
}

TEST_CASE("serialize_integers", "[json]") {
    SECTION("bad_values") {
        std::vector<std::string> to_check = {"", " ", "1e", "2E", "00", "a"};
        for (const auto& str : to_check) {
            std::stringstream is{str};
            uint64_t read_val;
            JsonIn jsin(is);
            CHECK_THROWS(jsin.read(read_val, true));
            CAPTURE(read_val);
            CAPTURE(str);
        }
    }

    SECTION("space_padded") {
        std::vector<std::string> to_check = {"   123   ", "  456", "789   "};
        for (const auto& str : to_check) {
            std::stringstream is{str};
            uint64_t read_val;
            JsonIn jsin(is);
            CHECK(jsin.read(read_val, true));
            CAPTURE(read_val);
            CAPTURE(str);
        }
    }

    SECTION("single_digit") {
        for (uint32_t i = -9; i <= 9; i++) {
            std::stringstream os;
            JsonOut jsout(os);
            jsout.write(i);
            auto str = os.str();
            CAPTURE(i);
            CAPTURE(str);

            std::stringstream is{str};
            uint64_t read_val;
            JsonIn jsin(is);
            CHECK(jsin.read(read_val));
            CAPTURE(read_val);

            CHECK(read_val == i);
        }
    }

    SECTION("exponent") {
        for (uint32_t i = -9; i <= 9; i++) {
            std::string str = string_format("1e%d", i);
            std::stringstream is{str};
            uint64_t read_val;
            JsonIn jsin(is);
            CHECK(jsin.read(read_val, true));
            uint64_t expectedval = std::pow(10, i);
            CHECK(read_val == expectedval);
            CAPTURE(read_val);
            CAPTURE(str);
        }
    }

    SECTION("random_unsigned") {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<uint64_t>
            distrib(std::numeric_limits<uint64_t>::min(), std::numeric_limits<uint64_t>::max());

        for (int i = 0; i < 100000; i++) { test_number_roundtrip<uint64_t>(distrib(gen), 0, 0); }
    }

    SECTION("random_signed") {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<int64_t>
            distrib(std::numeric_limits<int64_t>::min(), std::numeric_limits<int64_t>::max());

        for (int i = 0; i < 100000; i++) { test_number_roundtrip<int64_t>(distrib(gen), 0, 0); }
    }
}

TEST_CASE("truncate_doubles", "[json]") {
    std::vector<std::pair<std::string, int>> test{
        std::make_pair("123456789.", 123456789),
        std::make_pair("12345678.9", 12345678),
        std::make_pair("1234567.89", 1234567),
        std::make_pair("123456.789", 123456),
        std::make_pair("12345.6789", 12345),
        std::make_pair("1234.56789", 1234),
        std::make_pair("123.456789", 123),
        std::make_pair("12.3456789", 12),
        std::make_pair("1.23456789", 1),
        std::make_pair("0.123456789", 0),

        std::make_pair("123456789e-0", 123456789),
        std::make_pair("123456789e-1", 12345678),
        std::make_pair("123456789e-2", 1234567),
        std::make_pair("123456789e-3", 123456),
        std::make_pair("123456789e-4", 12345),
        std::make_pair("123456789e-5", 1234),
        std::make_pair("123456789e-6", 123),
        std::make_pair("123456789e-7", 12),
        std::make_pair("123456789e-8", 1),
        std::make_pair("123456789e-9", 0),

        std::make_pair("0.123456789e9", 123456789),
        std::make_pair("0.123456789e8", 12345678),
        std::make_pair("0.123456789e7", 1234567),
        std::make_pair("0.123456789e6", 123456),
        std::make_pair("0.123456789e5", 12345),
        std::make_pair("0.123456789e4", 1234),
        std::make_pair("0.123456789e3", 123),
        std::make_pair("0.123456789e2", 12),
        std::make_pair("0.123456789e1", 1),
        std::make_pair("0.123456789e0", 0),
    };

    for (auto& [k, v] : test) {
        std::stringstream is{k};
        auto read_val = int{};
        JsonIn jsin(is);
        CHECK(jsin.read(read_val));
        CAPTURE(read_val);

        CHECK(read_val == v);
    }
}

/// yyjson reads the numbers "1.", ".5", "+1" and "0x10". The test reads each one as a float.
/// JsonIn must give 1 and 0.5 for the first two, and errors that point at the "+" and the "x"
/// for the other two. It also reads "[.5]" through JsonArray and an object with "+1" in a "//"
/// member, which must work, and "[.]", "[-]" and "[1e]", which must be errors.
TEST_CASE("reads_bare_decimal_points_and_rejects_plus_signs_and_hex_numbers", "[json]") {
    const auto restore_format = restore_on_out_of_scope<error_log_format_t>(error_log_format);
    error_log_format = error_log_format_t::human_readable;
    const auto read = [](const std::string& text) {
        auto is = std::istringstream(text);
        auto jsin = JsonIn(is);
        return jsin.get_float();
    };
    CHECK(read("1.") == 1.0);
    CHECK(read(".5") == 0.5);
    CHECK_THROWS_WITH(read("+1"), Catch::Contains("1:1: expecting number but found '+'"));
    CHECK_THROWS_WITH(read("0x10"), Catch::Contains("1:2: missing comma"));
    const auto read_first = [](const std::string& text) {
        auto is = std::istringstream(text);
        auto jsin = JsonIn(is);
        return jsin.get_array().get_float(0);
    };
    CHECK(read_first("[.5]") == 0.5);
    for (const auto* bad : {"[.]", "[-]", "[1e]"}) { CHECK_THROWS_AS(read_first(bad), JsonError); }
    auto is = std::istringstream(R"({ "//": +1 })");
    auto jsin = JsonIn(is);
    CHECK(jsin.get_object().size() == 1);
}

TEST_CASE("serialize_doubles", "[json]") {
    // 64-bit IEEE 754 float -> text -> float roundtrip is only guaranteed for 15 decimal digits
    constexpr double eps = 1E-15;

    SECTION("validate_checker") {
        for (int i = 0; i < std::numeric_limits<double>::max_exponent10; i++) {
            double a = std::pow(10, i);
            double b = std::pow(10, i - 1);
            bool flag = approximatelyEqual(a, b, eps, 4);
            double delta = fabs(b - a);
            CAPTURE(delta);
            CHECK_FALSE(flag);
        }
    }

    SECTION("bad_values") {
        std::vector<std::string> to_check = {"", " ", "1e", "2E", "00", "a"};
        for (const auto& str : to_check) {
            std::stringstream is{str};
            double read_val;
            JsonIn jsin(is);
            CHECK_THROWS(jsin.read(read_val, true));
            CAPTURE(read_val);
            CAPTURE(str);
        }
    }

    SECTION("space_padded") {
        std::vector<std::string> to_check = {"   123   ", "  456", "789   "};
        for (const auto& str : to_check) {
            std::stringstream is{str};
            double read_val;
            JsonIn jsin(is);
            CHECK(jsin.read(read_val, true));
            CAPTURE(read_val);
            CAPTURE(str);
        }
    }

    SECTION("single_digit") {
        for (int i = 0; i <= 9; i++) {
            std::stringstream os;
            JsonOut jsout(os);
            jsout.write(i);
            auto str = os.str();
            CAPTURE(i);
            CAPTURE(str);

            std::stringstream is{str};
            double read_val;
            JsonIn jsin(is);
            CHECK(jsin.read(read_val));
            CAPTURE(read_val);

            CHECK(read_val == i);
        }
    }

    SECTION("test_exponents") {
        for (int i = -std::numeric_limits<double>::max_exponent10;
             i <= std::numeric_limits<double>::max_exponent10; i++) {
            test_number_roundtrip(std::pow(10, i), eps, 4);
        }
    }

    SECTION("random_doubles_large") {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_real_distribution<>
            distrib(std::numeric_limits<double>::min(), std::numeric_limits<double>::max());

        for (int i = 0; i < 100000; i++) { test_number_roundtrip(distrib(gen), eps, 4); }
    }
    SECTION("random_doubles_small") {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<uint64_t> distrib(0, 999999999999999UL);

        for (int i = 0; i < 100000; i++) {
            // Generate a synthetic double with 15 decimal digits
            // so it can survive the round trip from text and back
            std::string str = string_format("0.%015d", distrib(gen));
            const double dbl = std::atof(str.c_str());

            test_number_roundtrip(dbl, eps, 4);
        }
    }
}

namespace {

/// Sample file for the parser tests. Its members are not in name order.
const auto parse_sample = std::string(R"({
  "d": -1.5e3,
  "a": {
    "y": { "name": "a nested value that is long enough to be cached", "n": 7 },
    "x": [ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22 ]
  },
  "b": "caf\u00e9 \"q\" \u6f22 é\n",
  "c": [ { "k": "v", "pad": "padding padding padding padding padding padding padding" } ]
})");

struct parsed_sample {
    std::vector<std::string> names;
    double d = 0;
    int x_sum = 0;
    std::string y_name;
    int y_n = 0;
    std::string b;
    std::string c_k;

    auto operator==(const parsed_sample&) const -> bool = default;
};

auto read_nested_a(const JsonObject& a, parsed_sample& out) -> void {
    const auto y = a.get_object("y");
    out.y_name = y.get_string("name");
    out.y_n = y.get_int("n");
    for (const auto v : a.get_array("x")) { out.x_sum += v.get_int(); }
}

auto parse_sample_from(std::istream& stream) -> parsed_sample {
    auto jsin = JsonIn(stream);
    const auto jo = jsin.get_object();
    auto out = parsed_sample{};
    for (const auto member : jo) { out.names.push_back(member.name()); }
    out.d = jo.get_float("d");
    read_nested_a(jo.get_object("a"), out);
    out.b = jo.get_string("b");
    for (const auto c : jo.get_array("c")) {
        const auto co = c.get_object();
        co.allow_omitted_members();
        out.c_k = co.get_string("k");
        co.get_string("pad");
    }
    return out;
}

} // namespace

/// Reads the sample through JsonObject and JsonArray: the member names in order, a number with
/// an exponent, nested objects and arrays, and escapes in a string must give the written values.
/// The test reads the sample through std::istringstream and through memory_istream, and both must
/// give the same values.
TEST_CASE("json_parses_sample_values", "[json]") {
    auto string_stream = std::istringstream(parse_sample);
    auto memory_stream = memory_istream(parse_sample);

    const auto expected = parse_sample_from(string_stream);
    CHECK(expected.names == std::vector<std::string>{"a", "b", "c", "d"});
    CHECK(expected.d == -1500.0);
    CHECK(expected.x_sum == 253);
    CHECK(expected.y_name == "a nested value that is long enough to be cached");
    CHECK(expected.y_n == 7);
    CHECK(expected.b == "café \"q\" 漢 é\n");
    CHECK(expected.c_k == "v");
    CHECK(parse_sample_from(memory_stream) == expected);
}

/// Deferred data loading reads an object again from its source location, with a second reader
/// of the same parsed document. The test skips "a" in the first reader, reads "a" in a second
/// reader at the location of "a", and then continues in the first. Both must read the correct
/// values.
TEST_CASE("json_reader_reads_member_again_from_source_location", "[json]") {
    const auto doc = parse_json_dom(parse_sample);
    auto first = JsonIn(doc, std::string("sample.json"));
    const auto top = first.get_object();
    top.allow_omitted_members();
    const auto a_location = top.get_member_source_location("a");

    auto second = JsonIn(doc, a_location);
    auto out = parsed_sample{};
    read_nested_a(second.get_object(), out);
    CHECK(out.x_sum == 253);
    CHECK(out.y_name == "a nested value that is long enough to be cached");
    CHECK(out.y_n == 7);

    // The first reader still reads members after the skipped ones.
    CHECK(top.get_string("b") == "café \"q\" 漢 é\n");
    CHECK(top.get_float("d") == -1500.0);
}

/// JsonObject sorts its members, so it checks for duplicate names itself. A file with two "b"
/// members must give an error.
TEST_CASE("json_object_rejects_duplicate_members", "[json]") {
    auto stream = memory_istream(R"({ "b": 1, "a": 2, "b": 3 })");
    auto jsin = JsonIn(stream);
    CHECK_THROWS_WITH(jsin.get_object(), Catch::Contains("duplicate entry in json object"));
}

/// Checks that text after the root value is an error. json_formatter writes back only the root
/// value, so it would delete such text. The test skips an object and an array with "x", a second
/// array or a stray "]" after them and expects an error at that text. Then it skips values with a
/// comment and spaces after them and expects no error.
TEST_CASE("rejects_text_after_the_root_value", "[json]") {
    const auto restore_format = restore_on_out_of_scope<error_log_format_t>(error_log_format);
    error_log_format = error_log_format_t::human_readable;
    const auto skip = [](const std::string& text) {
        auto stream = std::istringstream(text);
        auto jsin = JsonIn(stream);
        jsin.skip_value();
    };
    CHECK_THROWS_WITH(skip(R"({ "id": "a" } x)"), Catch::Contains("1:15: unexpected content"));
    CHECK_THROWS_WITH(skip("[1] x"), Catch::Contains("1:5: unexpected content"));
    CHECK_THROWS_WITH(skip("[1]\n[2]"), Catch::Contains("2:1: unexpected content"));
    CHECK_THROWS_WITH(skip("[1] ]"), Catch::Contains("1:5: unexpected content"));
    CHECK_NOTHROW(skip("{ \"id\": \"a\" }\n// note\n/* end */ \n"));
    CHECK_NOTHROW(skip("[1] // note"));
}

/// Checks strings with a raw control character, invalid UTF-8 or an invalid escape. yyjson rejects
/// a whole text with such a string, but JsonIn must give the error only for a string that it
/// reads. Third-party mods and old saves can have such strings in "//" comment members, which no
/// code reads. Reads an object with such strings in "//" members and in a skipped object, then
/// reads such a string as a member value and as a member name. Only the reads must fail, at the
/// bad byte. A raw line break or a lone surrogate escape in any string is an error for the whole
/// text.
TEST_CASE("rejects_invalid_strings_only_when_they_are_read", "[json]") {
    const auto restore_format = restore_on_out_of_scope<error_log_format_t>(error_log_format);
    error_log_format = error_log_format_t::human_readable;
    {
        auto stream = std::istringstream(
            "{ \"//\": \"a\tb\", \"//2\": \"c\x80\", \"//3\": { \"d\x80\": 1 }, \"id\": \"x\" }");
        auto jsin = JsonIn(stream);
        CHECK(jsin.get_object().get_string("id") == "x");
    }
    const auto read_id = [](const std::string& text) {
        auto stream = std::istringstream(text);
        auto jsin = JsonIn(stream);
        auto jo = jsin.get_object();
        jo.allow_omitted_members();
        return jo.get_string("id");
    };
    CHECK_THROWS_WITH(read_id("{ \"id\": \"a\tb\" }"),
                      Catch::Contains("1:11: unexpected control character in string"));
    CHECK_THROWS_WITH(
        read_id("{ \"id\": \"a\x80\" }"),
        Catch::Contains("1:11: invalid utf-8 encoding in string", Catch::CaseSensitive::No));
    CHECK_THROWS_WITH(
        read_id("{ \"i\x80\": 1, \"id\": \"x\" }"),
        Catch::Contains("1:5: invalid utf-8 encoding in string", Catch::CaseSensitive::No));
    CHECK(read_id("{ \"//\": \"data\\json\\items\", \"id\": \"ok\" }") == "ok");
    CHECK_THROWS_WITH(read_id("{ \"id\": \"data\\json\\items\" }"),
                      Catch::Contains("1:14: invalid escaped sequence in string"));
    CHECK_THROWS_WITH(read_id("{ \"//\": \"a\nb\", \"id\": \"x\" }"),
                      Catch::Contains("1:11: unexpected control character in string"));
    CHECK_THROWS_WITH(read_id("{ \"//\": \"\\ud800\", \"id\": \"x\" }"),
                      Catch::Contains("1:10: no low surrogate in string"));
}

/// Checks the member list of a JsonObject. Its member names are views of the keys in the parsed
/// document, and JsonObject sorts the list by name after it reads the object. The test reads "xz",
/// looks up the missing "y", a prefix of "yz", and iterates the members. "y" must not be found, and
/// the members must come in the name order "x", "xz", "yz".
TEST_CASE("json_object_finds_exact_names_and_iterates_by_name", "[json]") {
    auto stream = std::istringstream(R"({ "yz": 1, "xz": 2, "x": 3 })");
    auto jsin = JsonIn(stream);
    const auto jo = jsin.get_object();
    CHECK(jo.get_int("xz") == 2);
    CHECK_FALSE(jo.has_member("y"));
    auto names = std::vector<std::string>{};
    for (const JsonMember member : jo) { names.push_back(member.name()); }
    CHECK(names == std::vector<std::string>{"x", "xz", "yz"});
}

/// When a JsonObject is destroyed, it reports the members that the code did not read. JsonObject
/// marks each read member in its entry of the member list. The test reads "a" and "c" and
/// leaves "b". Only "b" must be reported. Members that start with "//" are comments.
TEST_CASE("json_object_reports_only_unvisited_members", "[json]") {
    const auto message = capture_debugmsg_during([]() {
        auto stream = memory_istream(R"({ "c": 1, "a": 2, "b": 3, "// note": 4 })");
        auto jsin = JsonIn(stream, std::string("sample.json"));
        const auto jo = jsin.get_object();
        jo.get_int("a");
        jo.get_int("c");
    });
    const auto reported = std::string("Invalid or misplaced field name");
    CHECK(message.find(reported + R"( "b")") != std::string::npos);
    CHECK(message.find(reported) == message.rfind(reported));
}
