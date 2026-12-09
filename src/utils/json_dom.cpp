#include "utils/json_dom.h"

#include <algorithm>
#include <string_view>

namespace {

/// Value indices must fit the JsonIn positions (4 per value) in an int.
constexpr auto max_values = uint32_t{1} << 29;

/// Walks a text that yyjson accepted, numbering values in pool order.
struct offset_walker {
    std::string_view text;
    json_dom_doc::source_offsets& out;
    size_t pos = 0;
    uint32_t next = 0;

    auto ch() const -> char { return pos < text.size() ? text[pos] : '\0'; }

    /// Skips whitespace and comments like yyjson.
    auto skip_whitespace() -> void {
        while (true) {
            while (is_json_whitespace(ch())) { ++pos; }
            if (ch() != '/' || pos + 1 >= text.size()) { return; }
            if (text[pos + 1] == '/') {
                pos = std::min(text.find_first_of("\r\n", pos + 2), text.size());
            } else if (text[pos + 1] == '*') {
                const auto end = text.find("*/", pos + 2);
                pos = end == std::string_view::npos ? text.size() : end + 2;
            } else {
                return;
            }
        }
    }

    /// Walks the array or object `idx` from its opening bracket at `pos`.
    auto container(const uint32_t idx, const char close) -> void {
        ++pos;
        auto before = static_cast<int>(pos);
        while (true) {
            skip_whitespace();
            if (ch() == close) { break; }
            value(before);
            if (close == '}') {
                skip_whitespace();
                ++pos; // ':'
                value(static_cast<int>(pos));
            }
            skip_whitespace();
            if (ch() != ',') { break; }
            ++pos;
            before = static_cast<int>(pos);
        }
        skip_whitespace();
        out.close[idx] = static_cast<int>(pos);
        ++pos;
    }

    auto value(const int before) -> void {
        const auto idx = next++;
        if (idx >= out.before.size()) { return; }
        out.before[idx] = before;
        skip_whitespace();
        out.at[idx] = static_cast<int>(pos);
        switch (ch()) {
            case '{':
                container(idx, '}');
                return;
            case '[':
                container(idx, ']');
                return;
            case '"':
                for (++pos; pos < text.size() && text[pos] != '"'; ++pos) {
                    if (text[pos] == '\\') { ++pos; }
                }
                out.close[idx] = static_cast<int>(pos);
                ++pos;
                return;
            case 't':
            case 'n':
                pos += 4;
                return;
            case 'f':
                pos += 5;
                return;
            default:
                // A number ends at whitespace, a comment or the next token.
                pos = std::min(text.find_first_of(" \t\r\n/,]}", pos), text.size());
                return;
        }
    }
};

constexpr auto flags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS | YYJSON_READ_ALLOW_EXT_NUMBER
    | YYJSON_READ_NUMBER_AS_RAW;

/// Fills `string_errors` of `d`, read with the lenient flags, with each string that yyjson rejects
/// by itself. A raw line break in any string rejects the whole text.
auto find_string_errors(json_dom_doc& d) -> void {
    const auto& offsets = d.offsets();
    for (auto i = uint32_t{0}; i < d.count; ++i) {
        if (!unsafe_yyjson_is_str(d.root + i)) { continue; }
        const auto first = static_cast<size_t>(offsets.at[i]);
        const auto last = static_cast<size_t>(offsets.close[i]);
        const auto length = std::min(last + 1, d.text.size()) - first;
        if (const auto line_break =
                std::string_view(d.text).substr(first, length).find_first_of("\r\n");
            line_break != std::string_view::npos) {
            d.doc.reset();
            d.root = nullptr;
            d.count = 0;
            d.parent.clear();
            d.string_errors.clear();
            d.error = "unexpected control character in string";
            d.error_offset = first + line_break;
            return;
        }
        auto err = yyjson_read_err{};
        yyjson_doc_free(yyjson_read_opts(d.text.data() + first, length, flags, nullptr, &err));
        if (err.code != YYJSON_READ_SUCCESS) {
            d.string_errors.emplace(
                i, json_dom_doc::string_error{.message = err.msg, .offset = first + err.pos});
        }
    }
}

} // namespace

auto yyjson_doc_deleter::operator()(yyjson_doc* const doc) const -> void { yyjson_doc_free(doc); }

auto is_json_whitespace(const char c) -> bool {
    return c == ' ' || c == '\n' || c == '\t' || c == '\r';
}

auto json_dom_doc::offsets() const -> const source_offsets& {
    std::call_once(offsets_once_, [this] {
        offsets_.before.assign(count, 0);
        offsets_.at.assign(count, 0);
        offsets_.close.assign(count, 0);
        auto walker = offset_walker{.text = text, .out = offsets_, .pos = start};
        walker.value(static_cast<int>(start));
    });
    return offsets_;
}

auto parse_json_dom(std::string text, const size_t start) -> std::shared_ptr<const json_dom_doc> {
    auto result = std::make_shared<json_dom_doc>();
    auto err = yyjson_read_err{};
    auto& doc = result->doc;
    doc.reset(yyjson_read_opts(text.data() + start, text.size() - start, flags, nullptr, &err));
    // yyjson rejects the whole text for a raw control character, invalid UTF-8 or an invalid escape
    // in any string. Read the text again and allow them, and give the error only for a string that
    // is read. "\x" without hex digits, "\1" to "\9", a bad "\u" escape and a lone surrogate still
    // reject the whole text.
    const auto lenient = !doc && err.code == YYJSON_READ_ERROR_INVALID_STRING;
    if (lenient) {
        doc.reset(yyjson_read_opts(
            text.data() + start, text.size() - start,
            flags | YYJSON_READ_ALLOW_INVALID_UNICODE | YYJSON_READ_ALLOW_EXT_ESCAPE, nullptr,
            &err));
    }
    result->text = std::move(text);
    result->start = start;
    const auto count = yyjson_doc_get_val_count(doc.get());
    if (count >= max_values) {
        doc.reset();
        result->error = "too many values";
        return result;
    }
    if (!doc) {
        // An empty text reads as the end of a stream, like before the first value.
        if (start < result->text.size() && err.code != YYJSON_READ_ERROR_EMPTY_CONTENT) {
            result->error = err.msg;
            result->error_offset = start + err.pos;
        }
        return result;
    }
    result->root = yyjson_doc_get_root(doc.get());
    result->count = static_cast<uint32_t>(count);
    result->parent.resize(count);
    struct frame {
        uint32_t idx = 0;
        uint32_t end = 0;
        bool object = false;
        bool next_is_key = false;
    };
    auto open = std::vector<frame>{};
    for (auto i = uint32_t{0}; i < result->count; ++i) {
        while (!open.empty() && i >= open.back().end) { open.pop_back(); }
        const auto* const v = result->root + i;
        if (open.empty()) {
            result->parent[i] = json_dom_doc::no_parent;
        } else {
            auto& f = open.back();
            const auto key = f.object && f.next_is_key;
            result->parent[i] = f.idx | (key ? json_dom_doc::key_bit : 0);
            f.next_is_key = f.object && !f.next_is_key;
        }
        if (unsafe_yyjson_is_ctn(v)) {
            open.push_back(frame{
                .idx = i,
                .end = static_cast<uint32_t>(unsafe_yyjson_get_next(v) - result->root),
                .object = unsafe_yyjson_is_obj(v),
                .next_is_key = true});
        }
    }
    if (lenient) { find_string_errors(*result); }
    return result;
}

auto parse_json_dom(std::istream& stream) -> std::shared_ptr<const json_dom_doc> {
    const auto start = std::max<std::streamoff>(stream.tellg(), 0);
    stream.seekg(0, std::ios::end);
    auto text = std::string(static_cast<size_t>(std::max<std::streamoff>(stream.tellg(), 0)), '\0');
    stream.seekg(0);
    stream.read(text.data(), static_cast<std::streamsize>(text.size()));
    // A text mode stream on Windows reads fewer characters than its size. The start offset comes
    // from tellg(), so a stream with text read before the JSON must be binary.
    text.resize(static_cast<size_t>(stream.gcount()));
    return parse_json_dom(std::move(text), static_cast<size_t>(start));
}
