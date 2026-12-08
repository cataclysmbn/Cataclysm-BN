#include "utils/string_formatter.h"

#include <cassert>
#include <cstdio>
#include <exception>
#include <iostream>
#include <stdexcept>

auto cata::string_formatter::consume_next_input() -> char {
    return current_index_in_format < format.size() ? format[current_index_in_format++] : '\0';
}

auto cata::string_formatter::get_current_input() const -> char {
    return current_index_in_format < format.size() ? format[current_index_in_format] : '\0';
}

auto cata::string_formatter::consume_next_input_if(const char c) -> bool {
    if (c == get_current_input()) {
        consume_next_input();
        return true;
    } else {
        return false;
    }
}

void cata::string_formatter::read_flags() {
    // Standard C flags only: MSVC's printf does not support glibc's ' and I flags.
    static const auto flag_characters = std::string("#0 +-");
    while (flag_characters.find(get_current_input()) != std::string::npos) {
        current_format.push_back(consume_next_input());
    }
}

auto cata::string_formatter::has_digit() const -> bool {
    const char c = get_current_input();
    return c >= '0' && c <= '9';
}

auto cata::string_formatter::read_argument_index() -> std::optional<int> {
    const char c = get_current_input();
    // can't use has_digit because '0' is not allowed as first character
    if (c >= '1' && c <= '9') {
        const size_t pos = format.find_first_not_of("012345678", current_index_in_format + 1);
        if (pos == std::string::npos || format[pos] != '$') { return std::nullopt; }
        const int result = parse_integer() - 1; // arguments are 1-based
        // We already know this is true because of the `find_first_not_of` check above.
        const bool had_next = consume_next_input_if('$');
        (void)had_next;
        assert(had_next);
        return result;
    } else {
        return std::nullopt;
    }
}

auto cata::string_formatter::parse_integer() -> int {
    int result = 0;
    while (has_digit()) {
        // TODO: Check for overflow
        result = result * 10 + (consume_next_input() - '0');
    }
    return result;
}

auto cata::string_formatter::read_number_or_argument_index() -> std::optional<int> {
    if (consume_next_input_if('*')) {
        if (!has_digit()) { return current_argument_index++; }
        const int index = parse_integer() - 1; // format specifiers are 1-based
        if (!consume_next_input_if('$')) { throw_error("expected '$' after field precision"); }
        return index;
    }
    while (has_digit()) { current_format.push_back(consume_next_input()); }
    return std::nullopt;
}

auto cata::string_formatter::read_width() -> std::optional<int> {
    return read_number_or_argument_index();
}

auto cata::string_formatter::read_precision() -> std::optional<int> {
    if (!consume_next_input_if('.')) { return std::nullopt; }
    current_format.push_back('.');
    return read_number_or_argument_index();
}

void cata::string_formatter::throw_error(const std::string& msg) const {
    // C++ standard wouldn't be C++ standard if they didn't implement a cool feature,
    // but then fuck it up in the worst possible way.
    // Behold: you can't concatenate std::string and std::string_view with operator+
    std::string err = msg;
    err += " at: \"";
    err += format.substr(0, current_index_in_format);
    err += "|";
    err += format.substr(current_index_in_format);
    err += "\"";
    throw std::runtime_error(err);
}

auto cata::handle_string_format_error() -> std::string {
    try {
        throw;
    } catch (const std::exception& err) { return err.what(); }
}

void cata::string_formatter::add_long_long_length_modifier() {
    current_format.insert(current_format.size() - 1, "ll");
}

void cata::string_formatter::discard_oct_hex_sign_flag() {
    current_format.erase(
        std::remove_if(current_format.begin(), current_format.end(),
                       [](char c) { return c == ' ' || c == '+'; }),
        current_format.end());
}

namespace {
template <typename T> auto c_format(const std::string& spec, const T value) -> std::string {
    const auto size = std::snprintf(nullptr, 0, spec.c_str(), value);
    if (size < 0) { throw std::runtime_error("invalid format specifier: " + spec); }
    auto result = std::string(static_cast<size_t>(size), '\0');
    // std::string keeps a writable terminator at data()[size()].
    if (std::snprintf(result.data(), result.size() + 1, spec.c_str(), value) != size) {
        throw std::runtime_error("inconsistent output for format specifier: " + spec);
    }
    return result;
}
} // namespace

namespace cata {
void string_formatter::do_formating(int value) { output.append(c_format(current_format, value)); }

void string_formatter::do_formating(signed long long int value) {
    output.append(c_format(current_format, value));
}

void string_formatter::do_formating(unsigned long long int value) {
    output.append(c_format(current_format, value));
}

void string_formatter::do_formating(double value) {
    output.append(c_format(current_format, value));
}

void string_formatter::do_formating(void* value) { output.append(c_format(current_format, value)); }

void string_formatter::do_formating(std::string_view value) {
    output.append(c_format(current_format, std::string(value).c_str()));
}
} // namespace cata

void cata_print_stdout(const std::string& s) { fputs(s.c_str(), stdout); }

void cata_print_stderr(const std::string& s) { fputs(s.c_str(), stderr); }
