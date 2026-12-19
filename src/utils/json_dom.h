#pragma once

// JSON texts parsed with yyjson, which JsonIn reads.
//
// yyjson stores the values of a document in one array (the value pool) in document order. Object
// keys are values too, each followed by its value. JsonIn names a value by its index in the pool.

#include <cstdint>
#include <istream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <yyjson.h>

// JsonIn depends on details of yyjson 0.13.0 that another version can change: value `i` of a
// document is `root + i` in the value pool, which yyjson documents as private, offset_walker in
// json_dom.cpp accepts the same text as the yyjson reader, and the tests check its error messages.
static_assert(
    YYJSON_VERSION_HEX == 0x000D00, "JsonIn needs yyjson 0.13.0, see CMakeModules/Yyjson.cmake.");

/// Frees a document from one translation unit: yyjson.h defines yyjson_doc_free static inline.
struct yyjson_doc_deleter {
    auto operator()(yyjson_doc* doc) const -> void;
};

/// A JSON text parsed with yyjson.
struct json_dom_doc {
    /// Marks object keys in `parent`.
    static constexpr auto key_bit = uint32_t{1} << 31;
    /// The parent of the root.
    static constexpr auto no_parent = key_bit - 1;

    /// Byte offsets in `text`, by value index. See JsonIn for the positions they belong to.
    struct source_offsets {
        /// Right after the token before the value: '[', '{', ',', ':' or the start.
        std::vector<int> before;
        /// The first byte of the value.
        std::vector<int> at;
        /// The closing bracket of an array or object, or the closing quote of a string.
        std::vector<int> close;
    };

    /// The text, for error messages and JsonObject::str().
    std::string text;
    /// Where the JSON starts in `text`, after what a stream had read before it.
    size_t start = 0;
    /// Null when the text is empty or yyjson rejects it.
    std::unique_ptr<yyjson_doc, yyjson_doc_deleter> doc;
    /// Why yyjson rejects the text, at byte `error_offset`.
    std::string error;
    size_t error_offset = 0;
    const yyjson_val* root = nullptr;
    uint32_t count = 0;
    /// Per value: the index of its array or object, or `no_parent`, with `key_bit` for object keys.
    /// Value `i` is `root + i`.
    std::vector<uint32_t> parent;

    /// Why yyjson rejects a string by itself, at byte `offset` of `text`.
    struct string_error {
        std::string message;
        size_t offset = 0;
    };
    /// Strings with a raw control character, invalid UTF-8 or an invalid escape, by value index.
    /// Reading such a string with JsonIn gives an error. A skipped string, such as a "//" comment
    /// member, can have them.
    std::unordered_map<uint32_t, string_error> string_errors;

    /// Walks `text` once on first use. Thread-safe.
    auto offsets() const -> const source_offsets&;

private:
    mutable std::once_flag offsets_once_;
    mutable source_offsets offsets_;
};

/// Whether `c` is a whitespace character of JSON.
auto is_json_whitespace(char c) -> bool;

/// Parses `text` from byte `start`. Comments, trailing commas and numbers such as "1." and ".5"
/// are allowed. Text after the first value other than whitespace and comments is an error. A raw
/// line break in a string is an error. Other raw control characters, invalid UTF-8 and most
/// invalid escapes go to `string_errors`.
auto parse_json_dom(std::string text, size_t start = 0) -> std::shared_ptr<const json_dom_doc>;
/// Parses the rest of `stream`. Byte offsets count from the start of the stream.
auto parse_json_dom(std::istream& stream) -> std::shared_ptr<const json_dom_doc>;
