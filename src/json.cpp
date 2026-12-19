#include "json.h"

#include <algorithm>
#include <bitset>
#include <cmath> // pow
#include <cstdint>
#include <cstdio>
#include <cstdlib> // strtoul
#include <exception>
#include <iterator>
#include <limits>
#include <locale> // ensure user's locale doesn't interfere with output
#include <set>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "cached_options.h"
#include "cata_utility.h"
#include "debug.h"
#include "utils/json_dom.h"
#include "utils/string_formatter.h"
#include "utils/string_utils.h"

// JSON parsing and serialization tools for Cataclysm-DDA.
// For documentation, see the included header, json.h.

namespace
{

/// Reads the digits of a number that yyjson accepted into number_sci_notation one by one. The
/// integer reads and get_float() need these parts for exact double bits and overflow errors.
auto number_from_text( const std::string_view text ) -> number_sci_notation
{
    auto ret = number_sci_notation{};
    auto next = size_t{ 0 };
    // ',' ends the number.
    const auto read = [&]() {
        return next < text.size() ? text[next++] : ',';
    };
    auto ch = read();
    auto mod_e = 0;
    ret.negative = ch == '-';
    if( ret.negative ) {
        ch = read();
    }
    for( ; ch >= '0' && ch <= '9'; ch = read() ) {
        ret.integral *= 10;
        ret.integral += ( ch - '0' );
    }
    if( ch == '.' ) {
        for( ch = read(); ch >= '0' && ch <= '9'; ch = read() ) {
            ret.fract *= 10;
            ret.fract += ( ch - '0' );
            mod_e -= 1;
        }
    }
    if( ch == 'e' || ch == 'E' ) {
        ch = read();
        const auto neg = ch == '-';
        if( neg || ch == '+' ) {
            ch = read();
        }
        for( ; ch >= '0' && ch <= '9'; ch = read() ) {
            ret.integral_exp *= 10;
            ret.integral_exp += ( ch - '0' );
        }
        if( neg ) {
            ret.integral_exp *= -1;
        }
    }
    ret.fract_exp += ret.integral_exp + mod_e;
    return ret;
}

/// The kinds of JsonIn positions, see json.h.
constexpr auto pos_before = 0;
constexpr auto pos_at = 1;
constexpr auto pos_open = 2;
constexpr auto pos_close = 3;

auto make_pos( const uint32_t idx, const int kind ) -> int { return static_cast<int>( idx * 4 ) + kind; }
auto index_of( const int pos ) -> uint32_t { return static_cast<uint32_t>( pos ) >> 2; }
auto kind_of( const int pos ) -> int { return pos & 3; }
auto end_pos( const json_dom_doc &doc ) -> int { return make_pos( doc.count, pos_before ); }
auto value_at( const json_dom_doc &doc, const uint32_t idx ) -> const yyjson_val * { return doc.root + idx; } // *NOPAD*

/// The index after value `idx` and everything in it.
auto subtree_end( const json_dom_doc &doc, const uint32_t idx ) -> uint32_t
{
    return static_cast<uint32_t>( unsafe_yyjson_get_next( value_at( doc, idx ) ) - doc.root );
}

/// The position right inside array or object `idx`.
auto inside( const yyjson_val *const v, const uint32_t idx ) -> int
{
    return unsafe_yyjson_get_len( v ) == 0 ? make_pos( idx, pos_open ) :
           make_pos( idx + 1, pos_before );
}

auto has_type( const yyjson_val *const v, const yyjson_type type ) -> bool
{
    return v != nullptr && unsafe_yyjson_get_type( v ) == type;
}

/// Whether `pos` is the closing bracket of a container of `type`.
auto closes( const json_dom_doc &doc, const int pos, const yyjson_type type ) -> bool
{
    return pos < end_pos( doc ) && kind_of( pos ) == pos_close &&
           has_type( value_at( doc, index_of( pos ) ), type );
}

/// Why string value `idx` must not be read, or nullptr, see json_dom_doc::string_errors.
auto string_error_of( const json_dom_doc &doc,
                      const uint32_t idx ) -> const json_dom_doc::string_error * // *NOPAD*
{
    if( doc.string_errors.empty() ) {
        return nullptr;
    }
    const auto found = doc.string_errors.find( idx );
    return found == doc.string_errors.end() ? nullptr : &found->second;
}

/// The first character of `v` in the text.
auto first_char( const yyjson_val *const v ) -> char
{
    switch( unsafe_yyjson_get_type( v ) ) {
        case YYJSON_TYPE_OBJ:
            return '{';
        case YYJSON_TYPE_ARR:
            return '[';
        case YYJSON_TYPE_STR:
            return '"';
        case YYJSON_TYPE_NULL:
            return 'n';
        case YYJSON_TYPE_BOOL:
            return unsafe_yyjson_get_bool( v ) ? 't' : 'f';
        default:
            return unsafe_yyjson_get_raw( v )[0];
    }
}

/// The byte offset in the text where a text reader would be at `pos`.
auto byte_offset( const json_dom_doc &doc, const int pos ) -> int
{
    if( pos < 0 || pos >= end_pos( doc ) ) {
        return static_cast<int>( doc.text.size() );
    }
    const auto &offsets = doc.offsets();
    const auto idx = index_of( pos );
    switch( kind_of( pos ) ) {
        case pos_before:
            return offsets.before[idx];
        case pos_at:
            return offsets.at[idx];
        case pos_open:
            return offsets.at[idx] + 1;
        default:
            return offsets.close[idx];
    }
}

} // namespace

/* class JsonObject
 * represents a JSON object,
 * providing access to the underlying data.
 */
JsonObject::JsonObject( JsonIn &j )
{
    jsin = &j;
    start = jsin->tell();
    // cache the position of the value for each member
    positions = jsin->get_members();
    std::ranges::sort( positions, std::less<>(), &json_member_position::name );
    const auto dup = std::ranges::adjacent_find( positions, std::equal_to<>(),
                     &json_member_position::name );
    if( dup != positions.end() ) {
        // Point the error at the second duplicate in the text.
        j.seek( std::max( dup->offset, std::next( dup )->offset ) );
        j.error( "duplicate entry in json object" );
    }
    end_ = jsin->tell();
    final_separator = jsin->get_ate_separator();
}

auto JsonObject::find_member( const std::string &name ) const ->
std::vector<json_member_position>::const_iterator
{
    const auto iter = std::ranges::lower_bound( positions, name, std::less<>(),
                      &json_member_position::name );
    if( iter != positions.end() && iter->name == name ) {
        return iter;
    }
    return positions.end();
}

void JsonObject::mark_visited( const std::string &name ) const
{
    const auto iter = find_member( name );
    if( iter != positions.end() ) {
        iter->visited = true;
    }
}

void JsonObject::report_unvisited() const
{
    if(
        json_report_strict
        && report_unvisited_members
        && !reported_unvisited_members
        && !std::uncaught_exceptions()
    ) {
        reported_unvisited_members = true;
        for( const auto &p : positions ) {
            if( !p.visited && !p.name.starts_with( "//" ) ) {
                const auto name = std::string( p.name );
                try {
                    throw_error( string_format( "Invalid or misplaced field name \"%s\" in JSON data", name ), name );
                } catch( const JsonError &e ) {
                    debugmsg( "(json-error)\n%s", e.what() );
                }
            }
        }
    }
}

void JsonObject::finish()
{
    report_unvisited();
    if( jsin && jsin->good() ) {
        jsin->seek( end_ );
        jsin->set_ate_separator( final_separator );
    }
}

size_t JsonObject::size() const
{
    return positions.size();
}
bool JsonObject::empty() const
{
    return positions.empty();
}

void JsonObject::allow_omitted_members() const
{
    report_unvisited_members = false;
}

// Without throw_exception, return 0 for a missing member. Position 0 is before the root value,
// never at a member value (see Positions in JsonIn).
int JsonObject::verify_position( const std::string &name,
                                 const bool throw_exception ) const
{
    if( !jsin ) {
        if( throw_exception ) {
            throw JsonError( std::string( "member lookup on empty object: " ) + name );
        }
        return 0;
    }
    const auto iter = find_member( name );
    if( iter == positions.end() ) {
        if( throw_exception ) {
            jsin->seek( start );
            jsin->error( "member not found: " + name );
        }
        return 0;
    }
    return iter->offset;
}

bool JsonObject::has_member( const std::string &name ) const
{
    return find_member( name ) != positions.end();
}

std::string JsonObject::line_number() const
{
    jsin->seek( start );
    return jsin->line_number();
}

std::string JsonObject::str() const
{
    // If we're getting the string form, we might be re-parsing later, so don't
    // complain about unvisited members.
    allow_omitted_members();

    if( jsin && end_ >= 0 ) {
        return jsin->substr( start, end_ );
    } else {
        return "{}";
    }
}

void JsonObject::throw_error( const std::string &err, const std::string &name ) const
{
    if( !jsin ) {
        throw JsonError( err );
    }
    jsin->seek( verify_position( name, false ) );
    jsin->error( err );
}

void JsonArray::string_error( const std::string &err, int idx, int offset )
{
    if( jsin && idx >= 0 && static_cast<size_t>( idx ) < positions.size() ) {
        jsin->seek( positions[idx] );
        jsin->string_error( err, offset );
    } else {
        throw_error( err );
    }
}

void JsonArray::throw_error( const std::string &err )
{
    if( !jsin ) {
        throw JsonError( err );
    }
    jsin->error( err );
}

void JsonArray::throw_error( const std::string &err, int idx )
{
    if( !jsin ) {
        throw JsonError( err );
    }
    if( idx >= 0 && size_t( idx ) < positions.size() ) {
        jsin->seek( positions[idx] );
    }
    jsin->error( err );
}

void JsonObject::throw_error( const std::string &err ) const
{
    if( !jsin ) {
        throw JsonError( err );
    }
    jsin->error( err );
}

void JsonObject::show_warning( const std::string &err, bool debug ) const
{
    try {
        throw_error( err );
    } catch( const std::exception &e ) {
        debugmsg_of( debug ? DL::Debug : DL::Error, "%s", e.what() );
    }
}

void JsonObject::show_warning( const std::string &err, const std::string &name,
                               const bool debug ) const
{
    try {
        throw_error( err, name );
    } catch( const std::exception &e ) {
        debugmsg_of( debug ? DL::Debug : DL::Error, "%s", e.what() );
    }
}

void JsonArray::show_warning( const std::string &err, const bool debug )
{
    try {
        throw_error( err );
    } catch( const std::exception &e ) {
        debugmsg_of( debug ? DL::Debug : DL::Error, "%s", e.what() );
    }
}

void JsonArray::show_warning( const std::string &err, int idx, const bool debug )
{
    try {
        throw_error( err, idx );
    } catch( const std::exception &e ) {
        debugmsg_of( debug ? DL::Debug : DL::Error, "%s", e.what() );
    }
}

void JsonValue::show_warning( const std::string &err, const bool debug ) const
{
    try {
        throw_error( err );
    } catch( const std::exception &e ) {
        debugmsg_of( debug ? DL::Debug : DL::Error, "%s", e.what() );
    }
}

JsonIn *JsonObject::get_raw( const std::string &name ) const
{
    int pos = verify_position( name );
    mark_visited( name );
    jsin->seek( pos );
    return jsin;
}

auto JsonObject::get_member_source_location( const std::string &name ) const -> json_source_location
{
    const auto pos = verify_position( name );
    mark_visited( name );
    auto loc = json_source_location{ .path = jsin->get_path(), .offset = pos };
    if( !loc.path ) {
        jsin->seek( pos );
        jsin->error( "JsonObject::get_member_source_location called but the path is unknown" );
    }
    return loc;
}

json_source_location JsonObject::get_source_location() const
{
    if( !jsin ) {
        throw JsonError( "JsonObject::get_source_location called when stream is null" );
    }
    json_source_location loc;
    loc.path = jsin->get_path();
    if( !loc.path ) {
        jsin->seek( start );
        jsin->error( "JsonObject::get_source_location called but the path is unknown" );
    }
    loc.offset = start;
    return loc;
}

/* returning values by name */

bool JsonObject::get_bool( const std::string &name ) const
{
    return get_member( name ).get_bool();
}

bool JsonObject::get_bool( const std::string &name, const bool fallback ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return fallback;
    }
    mark_visited( name );
    jsin->seek( pos );
    return jsin->get_bool();
}

int JsonObject::get_int( const std::string &name ) const
{
    return get_member( name ).get_int();
}

int JsonObject::get_int( const std::string &name, const int fallback ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return fallback;
    }
    mark_visited( name );
    jsin->seek( pos );
    return jsin->get_int();
}

double JsonObject::get_float( const std::string &name ) const
{
    return get_member( name ).get_float();
}

double JsonObject::get_float( const std::string &name, const double fallback ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return fallback;
    }
    mark_visited( name );
    jsin->seek( pos );
    return jsin->get_float();
}

std::string JsonObject::get_string( const std::string &name ) const
{
    return get_member( name ).get_string();
}

std::string JsonObject::get_string( const std::string &name, const std::string &fallback ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return fallback;
    }
    mark_visited( name );
    jsin->seek( pos );
    return jsin->get_string();
}

/* returning containers by name */

JsonArray JsonObject::get_array( const std::string &name ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return JsonArray();
    }
    mark_visited( name );
    jsin->seek( pos );
    return JsonArray( *jsin );
}

std::vector<int> JsonObject::get_int_array( const std::string &name ) const
{
    std::vector<int> ret;
    for( const int entry : get_array( name ) ) {
        ret.push_back( entry );
    }
    return ret;
}

std::vector<std::string> JsonObject::get_string_array( const std::string &name ) const
{
    std::vector<std::string> ret;
    for( const std::string entry : get_array( name ) ) {
        ret.push_back( entry );
    }
    return ret;
}

JsonObject JsonObject::get_object( const std::string &name ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return JsonObject();
    }
    mark_visited( name );
    jsin->seek( pos );
    return jsin->get_object();
}

/* non-fatal member existence and type testing */

bool JsonObject::has_null( const std::string &name ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return false;
    }
    mark_visited( name );
    jsin->seek( pos );
    return jsin->test_null();
}

bool JsonObject::has_bool( const std::string &name ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return false;
    }
    jsin->seek( pos );
    return jsin->test_bool();
}

bool JsonObject::has_number( const std::string &name ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return false;
    }
    jsin->seek( pos );
    return jsin->test_number();
}

bool JsonObject::has_string( const std::string &name ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return false;
    }
    jsin->seek( pos );
    return jsin->test_string();
}

bool JsonObject::has_array( const std::string &name ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return false;
    }
    jsin->seek( pos );
    return jsin->test_array();
}

bool JsonObject::has_object( const std::string &name ) const
{
    int pos = verify_position( name, false );
    if( !pos ) {
        return false;
    }
    jsin->seek( pos );
    return jsin->test_object();
}

/* class JsonArray
 * represents a JSON array,
 * providing access to the underlying data.
 */
JsonArray::JsonArray( JsonIn &j )
{
    jsin = &j;
    start = jsin->tell();
    index = 0;
    // cache the position of each element
    jsin->start_array();
    while( !jsin->end_array() ) {
        positions.push_back( jsin->tell() );
        jsin->skip_value();
    }
    end_ = jsin->tell();
    final_separator = jsin->get_ate_separator();
}

JsonArray::JsonArray( const JsonArray &ja )
{
    jsin = ja.jsin;
    start = ja.start;
    index = 0;
    positions = ja.positions;
    end_ = ja.end_;
    final_separator = ja.final_separator;
}

JsonArray &JsonArray::operator=( const JsonArray &ja )
{
    jsin = ja.jsin;
    start = ja.start;
    index = 0;
    positions = ja.positions;
    end_ = ja.end_;
    final_separator = ja.final_separator;

    return *this;
}

void JsonArray::finish()
{
    if( jsin && jsin->good() ) {
        jsin->seek( end_ );
        jsin->set_ate_separator( final_separator );
    }
}

bool JsonArray::has_more() const
{
    return index < positions.size();
}
size_t JsonArray::size() const
{
    return positions.size();
}
bool JsonArray::empty()
{
    return positions.empty();
}

std::string JsonArray::str()
{
    if( jsin ) {
        return jsin->substr( start, end_ );
    } else {
        return "[]";
    }
}

void JsonArray::verify_index( const size_t i ) const
{
    if( !jsin ) {
        throw JsonError( "tried to access empty array." );
    } else if( i >= positions.size() ) {
        jsin->seek( start );
        std::stringstream err;
        err << "bad index value: " << i;
        jsin->error( err.str() );
    }
}

/* iterative access */

JsonValue JsonArray::next()
{
    verify_index( index );
    return JsonValue( *jsin, positions[index++] );
}

bool JsonArray::next_bool()
{
    verify_index( index );
    jsin->seek( positions[index++] );
    return jsin->get_bool();
}

int JsonArray::next_int()
{
    verify_index( index );
    jsin->seek( positions[index++] );
    return jsin->get_int();
}

double JsonArray::next_float()
{
    verify_index( index );
    jsin->seek( positions[index++] );
    return jsin->get_float();
}

std::string JsonArray::next_string()
{
    verify_index( index );
    jsin->seek( positions[index++] );
    return jsin->get_string();
}

JsonArray JsonArray::next_array()
{
    verify_index( index );
    jsin->seek( positions[index++] );
    return jsin->get_array();
}

JsonObject JsonArray::next_object()
{
    verify_index( index );
    jsin->seek( positions[index++] );
    return jsin->get_object();
}

void JsonArray::skip_value()
{
    verify_index( index );
    ++index;
}

/* static access */

bool JsonArray::get_bool( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->get_bool();
}

int JsonArray::get_int( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->get_int();
}

double JsonArray::get_float( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->get_float();
}

std::string JsonArray::get_string( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->get_string();
}

JsonArray JsonArray::get_array( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->get_array();
}

JsonObject JsonArray::get_object( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->get_object();
}

/* iterative type checking */

bool JsonArray::test_null() const
{
    if( !has_more() ) {
        return false;
    }
    jsin->seek( positions[index] );
    return jsin->test_null();
}

bool JsonArray::test_bool() const
{
    if( !has_more() ) {
        return false;
    }
    jsin->seek( positions[index] );
    return jsin->test_bool();
}

bool JsonArray::test_number() const
{
    if( !has_more() ) {
        return false;
    }
    jsin->seek( positions[index] );
    return jsin->test_number();
}

bool JsonArray::test_string() const
{
    if( !has_more() ) {
        return false;
    }
    jsin->seek( positions[index] );
    return jsin->test_string();
}

bool JsonArray::test_bitset() const
{
    if( !has_more() ) {
        return false;
    }
    jsin->seek( positions[index] );
    return jsin->test_bitset();
}

bool JsonArray::test_array() const
{
    if( !has_more() ) {
        return false;
    }
    jsin->seek( positions[index] );
    return jsin->test_array();
}

bool JsonArray::test_object() const
{
    if( !has_more() ) {
        return false;
    }
    jsin->seek( positions[index] );
    return jsin->test_object();
}

/* random-access type checking */

bool JsonArray::has_null( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->test_null();
}

bool JsonArray::has_bool( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->test_bool();
}

bool JsonArray::has_number( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->test_number();
}

bool JsonArray::has_string( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->test_string();
}

bool JsonArray::has_array( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->test_array();
}

bool JsonArray::has_object( const size_t i ) const
{
    verify_index( i );
    jsin->seek( positions[i] );
    return jsin->test_object();
}

void add_array_to_set( std::unordered_set<std::string> &s, const JsonObject &json,
                       const std::string &name )
{
    for( const std::string line : json.get_array( name ) ) {
        s.insert( line );
    }
}

JsonIn::JsonIn( std::istream &s ) : doc( parse_json_dom( s ) ) {}

JsonIn::JsonIn( std::istream &s, const std::string &path )
    : doc( parse_json_dom( s ) ), path( make_shared_fast<std::string>( path ) ) {}

JsonIn::JsonIn( std::shared_ptr<const json_dom_doc> doc, const std::string &path )
    : doc( std::move( doc ) ), path( make_shared_fast<std::string>( path ) ) {}

JsonIn::JsonIn( std::shared_ptr<const json_dom_doc> doc, const json_source_location &loc )
    : doc( std::move( doc ) ), path( loc.path )
{
    seek( loc.offset );
}

auto JsonIn::tell() -> int
{
    if( eof || fail ) {
        fail = true;
        return -1;
    }
    return pos;
}
auto JsonIn::peek() -> char
{
    if( fail ) {
        return static_cast<char>( EOF );
    }
    if( pos >= end_pos( *doc ) ) {
        eof = true;
        return static_cast<char>( EOF );
    }
    const auto *const v = value_at( *doc, index_of( pos ) );
    const auto kind = kind_of( pos );
    if( kind == pos_open || kind == pos_close ) {
        return unsafe_yyjson_is_obj( v ) ? '}' : ']';
    }
    return first_char( v );
}
auto JsonIn::good() -> bool
{
    return !eof && !fail;
}

void JsonIn::seek( const int position )
{
    eof = false;
    fail = position < 0 || position > end_pos( *doc );
    pos = fail ? pos : position;
    ate_separator = false;
}

auto JsonIn::eat_whitespace() -> void
{
    if( fail ) {
        return;
    }
    if( pos >= end_pos( *doc ) ) {
        eof = true;
    } else if( kind_of( pos ) == pos_before || kind_of( pos ) == pos_open ) {
        ++pos;
    }
}

auto JsonIn::value_here() -> const yyjson_val * // *NOPAD*
{
    eat_whitespace();
    return eof || fail || kind_of( pos ) != pos_at ? nullptr : value_at( *doc, index_of( pos ) );
}

auto JsonIn::advance_past( const uint32_t idx ) -> void
{
    const auto parent = doc->parent[idx] & ~json_dom_doc::key_bit;
    if( parent == json_dom_doc::no_parent ) {
        pos = end_pos( *doc );
        eof = true;
        ate_separator = false;
        return;
    }
    const auto next = subtree_end( *doc, idx );
    ate_separator = next < subtree_end( *doc, parent );
    pos = ate_separator ? make_pos( next, pos_before ) : make_pos( parent, pos_close );
}

void JsonIn::skip_value()
{
    if( value_here() == nullptr ) {
        error( "expected JSON value but got '" + std::string( 1, peek() ) + "'" );
    }
    advance_past( index_of( pos ) );
}

void JsonIn::skip_null()
{
    read_null( true );
}

void JsonIn::skip_number()
{
    get_any_number();
}

std::string JsonIn::get_member_name()
{
    const auto *const v = value_here();
    const auto key = v != nullptr && ( doc->parent[index_of( pos )] & json_dom_doc::key_bit ) != 0;
    auto s = get_string();
    if( !key ) {
        eat_whitespace();
        error( "expected pair separator ':', not '" + std::string( 1, peek() ) + "'" );
    }
    return s;
}

std::string JsonIn::get_string()
{
    const auto *const v = value_here();
    if( !has_type( v, YYJSON_TYPE_STR ) ) {
        error( eof ? std::string( "couldn't find end of string, reached EOF." ) :
               "expected string but got '" + std::string( 1, peek() ) + "'" );
    }
    if( const auto *const bad = string_error_of( *doc, index_of( pos ) ) ) {
        error_at_byte( bad->message, static_cast<int>( bad->offset ) );
    }
    auto s = std::string( unsafe_yyjson_get_str( v ), unsafe_yyjson_get_len( v ) );
    advance_past( index_of( pos ) );
    return s;
}

// These functions get -INT_MIN and -INT64_MIN while very carefully avoiding any overflow.
constexpr static uint64_t neg_INT_MIN()
{
    static_assert( sizeof( int ) <= sizeof( int64_t ),
                   "neg_INT_MIN() assumed sizeof( int ) <= sizeof( int64_t )" );
    constexpr int x = std::numeric_limits<int>::min() + std::numeric_limits<int>::max();
    static_assert( x >= 0 || x + std::numeric_limits<int>::max() >= 0,
                   "neg_INT_MIN assumed INT_MIN + INT_MAX >= -INT_MAX" );
    if( x < 0 ) {
        return static_cast<uint64_t>( std::numeric_limits<int>::max() ) + static_cast<uint64_t>( -x );
    } else {
        return static_cast<uint64_t>( std::numeric_limits<int>::max() ) - static_cast<uint64_t>( x );
    }
}
constexpr static uint64_t neg_INT64_MIN()
{
    constexpr int64_t x = std::numeric_limits<int64_t>::min() + std::numeric_limits<int64_t>::max();
    static_assert( x >= 0 || x + std::numeric_limits<int64_t>::max() >= 0,
                   "neg_INT64_MIN assumed INT64_MIN + INT64_MAX >= -INT64_MAX" );
    if( x < 0 ) {
        return static_cast<uint64_t>( std::numeric_limits<int64_t>::max() ) + static_cast<uint64_t>( -x );
    } else {
        return static_cast<uint64_t>( std::numeric_limits<int64_t>::max() ) - static_cast<uint64_t>( x );
    }
}

constexpr static bool overflow_add( const uint64_t lhs, const uint64_t rhs, uint64_t &result )
{
    const uint64_t r = lhs + rhs;
    if( r < lhs ) {
        return true;
    }
    result = r;
    return false;
}

constexpr static bool overflow_mul( const uint64_t lhs, const uint64_t rhs, uint64_t &result )
{
    if( lhs > std::numeric_limits<uint64_t>::max() / rhs ) {
        return true;
    }
    result = lhs * rhs;
    return false;
}

number_sci_notation JsonIn::get_any_int()
{
    number_sci_notation n = get_any_number();
    // Manually apply scientific notation, since std::pow converts to double under the hood.
    if( n.fract_exp < 0 ) {
        for( /* */; n.fract_exp < 0; ++n.fract_exp ) {
            n.fract /= 10ULL;
        }
    } else {
        for( /* */; n.fract_exp > 0; --n.fract_exp ) {
            if( overflow_mul( n.fract, 10, n.fract ) ) {
                error( "Specified order of magnitude too large -- encountered overflow applying it." );
            }
        }
    }

    if( n.integral_exp < 0 ) {
        for( /* */; n.integral_exp < 0; ++n.integral_exp ) {
            n.integral /= 10ULL;
        }
    } else {
        for( /* */; n.integral_exp > 0; --n.integral_exp ) {
            if( overflow_mul( n.integral, 10, n.integral ) ) {
                error( "Specified order of magnitude too large -- encountered overflow applying it." );
            }
            n.integral *= 10ULL;
        }
    }

    if( overflow_add( n.integral, n.fract, n.integral ) ) {
        error( "Specified order of magnitude too large -- encountered overflow applying it." ); // Overflow detected
    }
    n.fract = 0;

    return n;
}

int JsonIn::get_int()
{
    static_assert( sizeof( int ) <= sizeof( int64_t ),
                   "JsonIn::get_int() assumed sizeof( int ) <= sizeof( int64_t )" );
    number_sci_notation n = get_any_int();
    if( !n.negative && n.integral > static_cast<uint64_t>( std::numeric_limits<int>::max() ) ) {
        error( "Found a number greater than " + std::to_string( std::numeric_limits<int>::max() ) +
               " which is unsupported in this context." );
    } else if( n.negative && n.integral > neg_INT_MIN() ) {
        error( "Found a number less than " + std::to_string( std::numeric_limits<int>::min() ) +
               " which is unsupported in this context." );
    }
    if( n.negative ) {
        static_assert( neg_INT_MIN() <= static_cast<uint64_t>( std::numeric_limits<int>::max() )
                       || neg_INT_MIN() - static_cast<uint64_t>( std::numeric_limits<int>::max() )
                       <= static_cast<uint64_t>( std::numeric_limits<int>::max() ),
                       "JsonIn::get_int() assumed -INT_MIN - INT_MAX <= INT_MAX" );
        if( n.integral > static_cast<uint64_t>( std::numeric_limits<int>::max() ) ) {
            const uint64_t x = n.integral - static_cast<uint64_t>( std::numeric_limits<int>::max() );
            return -std::numeric_limits<int>::max() - static_cast<int>( x );
        } else {
            return -static_cast<int>( n.integral );
        }
    } else {
        return static_cast<int>( n.integral );
    }
}

unsigned int JsonIn::get_uint()
{
    number_sci_notation n = get_any_int();
    if( n.integral > std::numeric_limits<unsigned int>::max() ) {
        error( "Found a number greater than " +
               std::to_string( std::numeric_limits<unsigned int>::max() ) +
               " which is unsupported in this context." );
    }
    if( n.negative ) {
        error( "Unsigned integers cannot have a negative sign." );
    }
    return static_cast<unsigned int>( n.integral );
}

int64_t JsonIn::get_int64()
{
    number_sci_notation n = get_any_int();
    if( !n.negative && n.integral > static_cast<uint64_t>( std::numeric_limits<int64_t>::max() ) ) {
        error( "Signed integers greater than " +
               std::to_string( std::numeric_limits<int64_t>::max() ) + " not supported." );
    } else if( n.negative && n.integral > neg_INT64_MIN() ) {
        error( "Integers less than "
               + std::to_string( std::numeric_limits<int64_t>::min() ) + " not supported." );
    }
    if( n.negative ) {
        static_assert( neg_INT64_MIN() <= static_cast<uint64_t>( std::numeric_limits<int64_t>::max() )
                       || neg_INT64_MIN() - static_cast<uint64_t>( std::numeric_limits<int64_t>::max() )
                       <= static_cast<uint64_t>( std::numeric_limits<int64_t>::max() ),
                       "JsonIn::get_int64() assumed -INT64_MIN - INT64_MAX <= INT64_MAX" );
        if( n.integral > static_cast<uint64_t>( std::numeric_limits<int64_t>::max() ) ) {
            const uint64_t x = n.integral - static_cast<uint64_t>( std::numeric_limits<int64_t>::max() );
            return -std::numeric_limits<int64_t>::max() - static_cast<int64_t>( x );
        } else {
            return -static_cast<int64_t>( n.integral );
        }
    } else {
        return static_cast<int64_t>( n.integral );
    }
}

uint64_t JsonIn::get_uint64()
{
    number_sci_notation n = get_any_int();
    if( n.negative ) {
        error( "Unsigned integers cannot have a negative sign." );
    }
    return n.integral;
}

double JsonIn::get_float()
{
    number_sci_notation n = get_any_number();

    double int_part = n.integral * std::pow( 10.0f, n.integral_exp );
    double fract_part = n.fract * std::pow( 10.0f, n.fract_exp );
    double sum = fract_part + int_part;
    return n.negative ? -sum : sum;
}

number_sci_notation JsonIn::get_any_number()
{
    const auto *const v = value_here();
    if( !has_type( v, YYJSON_TYPE_RAW ) ) {
        error( eof ? std::string( "unexpected end of input" ) :
               "expecting number but found '" + std::string( 1, peek() ) + "'" );
    }
    const auto raw = std::string_view( unsafe_yyjson_get_raw( v ), unsafe_yyjson_get_len( v ) );
    // Reject "+1" and "0x10". yyjson accepts them together with "1." and ".5", and JsonIn accepts
    // only the last two.
    if( raw.front() == '+' ) {
        error( "expecting number but found '+'" );
    }
    if( const auto x = raw.find_first_of( "xX" ); x != std::string_view::npos ) {
        error( "missing comma", static_cast<int>( x ) );
    }
    advance_past( index_of( pos ) );
    return number_from_text( raw );
}

bool JsonIn::get_bool()
{
    const auto *const v = value_here();
    if( !has_type( v, YYJSON_TYPE_BOOL ) ) {
        error( "not a boolean value!  expected 't' or 'f' but got '" + std::string( 1, peek() ) +
               "'" );
    }
    advance_past( index_of( pos ) );
    return unsafe_yyjson_get_bool( v );
}

JsonObject JsonIn::get_object()
{
    return JsonObject( *this );
}
JsonArray JsonIn::get_array()
{
    return JsonArray( *this );
}

void JsonIn::start_array()
{
    const auto *const v = value_here();
    if( !has_type( v, YYJSON_TYPE_ARR ) ) {
        error( "tried to start array, but found '" + std::string( 1, peek() ) + "', not '['" );
    }
    pos = inside( v, index_of( pos ) );
    ate_separator = false;
}

bool JsonIn::end_array()
{
    eat_whitespace();
    if( fail || !closes( *doc, pos, YYJSON_TYPE_ARR ) ) {
        return false;
    }
    advance_past( index_of( pos ) );
    return true;
}

void JsonIn::start_object()
{
    const auto *const v = value_here();
    if( !has_type( v, YYJSON_TYPE_OBJ ) ) {
        error( "tried to start object, but found '" + std::string( 1, peek() ) + "', not '{'" );
    }
    pos = inside( v, index_of( pos ) );
    ate_separator = false;
}

auto JsonIn::get_members() -> std::vector<json_member_position>
{
    const auto *const v = value_here();
    if( !has_type( v, YYJSON_TYPE_OBJ ) ) {
        error( "tried to start object, but found '" + std::string( 1, peek() ) + "', not '{'" );
    }
    const auto idx = index_of( pos );
    auto members = std::vector<json_member_position>();
    members.reserve( unsafe_yyjson_get_len( v ) );
    // Each key is followed by its value.
    for( auto key = idx + 1; key < subtree_end( *doc, idx ); key = subtree_end( *doc, key + 1 ) ) {
        const auto *const k = value_at( *doc, key );
        if( const auto *const bad = string_error_of( *doc, key ) ) {
            error_at_byte( bad->message, static_cast<int>( bad->offset ) );
        }
        members.push_back( {
            .name = std::string_view( unsafe_yyjson_get_str( k ), unsafe_yyjson_get_len( k ) ),
            .offset = make_pos( key + 1, pos_before ),
        } );
    }
    advance_past( idx );
    return members;
}

bool JsonIn::end_object()
{
    eat_whitespace();
    if( fail || !closes( *doc, pos, YYJSON_TYPE_OBJ ) ) {
        return false;
    }
    advance_past( index_of( pos ) );
    return true;
}

bool JsonIn::test_null()
{
    return has_type( value_here(), YYJSON_TYPE_NULL );
}

bool JsonIn::test_bool()
{
    return has_type( value_here(), YYJSON_TYPE_BOOL );
}

bool JsonIn::test_number()
{
    return has_type( value_here(), YYJSON_TYPE_RAW );
}

bool JsonIn::test_string()
{
    return has_type( value_here(), YYJSON_TYPE_STR );
}

bool JsonIn::test_bitset()
{
    return test_string();
}

bool JsonIn::test_array()
{
    return has_type( value_here(), YYJSON_TYPE_ARR );
}

bool JsonIn::test_object()
{
    return has_type( value_here(), YYJSON_TYPE_OBJ );
}

/* non-fatal value setting by reference */

bool JsonIn::read_null( bool throw_on_error )
{
    if( !test_null() ) {
        return error_or_false( throw_on_error, "Expected null" );
    }
    advance_past( index_of( pos ) );
    return true;
}

bool JsonIn::read( bool &b, bool throw_on_error )
{
    if( !test_bool() ) {
        return error_or_false( throw_on_error, "Expected bool" );
    }
    b = get_bool();
    return true;
}

bool JsonIn::read( char &c, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    c = get_int();
    return true;
}

bool JsonIn::read( signed char &c, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    // TODO: test for overflow
    c = get_int();
    return true;
}

bool JsonIn::read( unsigned char &c, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    // TODO: test for overflow
    c = get_int();
    return true;
}

bool JsonIn::read( short unsigned int &s, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    // TODO: test for overflow
    s = get_int();
    return true;
}

bool JsonIn::read( short int &s, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    // TODO: test for overflow
    s = get_int();
    return true;
}

bool JsonIn::read( int &i, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    i = get_int();
    return true;
}

bool JsonIn::read( std::int64_t &i, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    i = get_int64();
    return true;
}

bool JsonIn::read( std::uint64_t &i, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    i = get_uint64();
    return true;
}

bool JsonIn::read( unsigned int &u, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    u = get_uint();
    return true;
}

bool JsonIn::read( float &f, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    f = get_float();
    return true;
}

bool JsonIn::read( double &d, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    d = get_float();
    return true;
}

bool JsonIn::read( std::string &s, bool throw_on_error )
{
    if( !test_string() ) {
        return error_or_false( throw_on_error, "Expected string" );
    }
    s = get_string();
    return true;
}

template<size_t N>
bool JsonIn::read( std::bitset<N> &b, bool throw_on_error )
{
    if( !test_bitset() ) {
        return error_or_false( throw_on_error, "Expected bitset" );
    }
    std::string tmp_string = get_string();
    if( tmp_string.length() > N ) {
        // If the loaded string contains more bits than expected, skip the most significant bits
        tmp_string.erase( 0, tmp_string.length() - N );
    }
    b = std::bitset<N> ( tmp_string );
    return true;
}

bool JsonIn::read( JsonDeserializer &j, bool throw_on_error )
{
    // can't know what type of json object it will deserialize from,
    // so just try to deserialize, catching any error.
    // TODO: non-verbose flag for JsonIn errors so try/catch is faster here
    try {
        j.deserialize( *this );
        return true;
    } catch( const JsonError & ) {
        if( throw_on_error ) {
            throw;
        }
        return false;
    }
}

#if defined(_MSC_VER)
bool JsonIn::read( long &i, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    i = static_cast<long>( get_int64() );
    return true;
}

bool JsonIn::read( unsigned long &u, bool throw_on_error )
{
    if( !test_number() ) {
        return error_or_false( throw_on_error, "Expected number" );
    }
    u = static_cast<unsigned long>( get_uint64() );
    return true;
}
#endif

/**
 * Get the normal form of a relative path. Does not work on absolute paths.
 * Slash and backslash are both treated as path separators and replaced with
 * slash. Trailing slashes are always removed.
 * TODO: figure out how to use std::filesystem on android ndk
 */
static std::string normalize_relative_path( const std::string &path )
{
    if( path.empty() ) {
        // normal form of an empty path is an empty path
        return path;
    }
    std::vector<std::string> names;
    for( size_t name_start = 0; name_start < path.size(); ) {
        const size_t name_end = std::min( path.find_first_of( "\\/", name_start ),
                                          path.size() );
        if( name_start < name_end ) {
            const std::string name = path.substr( name_start, name_end - name_start );
            if( name == "." ) {
                // do nothing
            } else if( name == ".." ) {
                if( names.empty() || names.back() == ".." ) {
                    names.emplace_back( name );
                } else {
                    names.pop_back();
                }
            } else {
                names.emplace_back( name );
            }
        }
        name_start = std::min( path.find_first_not_of( "\\/", name_end ),
                               path.size() );
    }
    if( names.empty() ) {
        return ".";
    } else {
        std::string normpath;
        for( auto it = names.begin(); it != names.end(); ++it ) {
            if( it != names.begin() ) {
                normpath += "/";
            }
            normpath += *it;
        }
        return normpath;
    }
}

/**
 * Escape special chars in github action command properties.
 * See https://github.com/actions/toolkit/blob/main/packages/core/src/command.ts
 */
static std::string escape_property( std::string str )
{
    switch( error_log_format ) {
        case error_log_format_t::human_readable:
            break;
        case error_log_format_t::github_action:
            replace_all( str, "%", "%25" );
            // NOLINTNEXTLINE(cata-text-style)
            replace_all( str, "\r", "%0D" );
            replace_all( str, "\n", "%0A" );
            replace_all( str, ":", "%3A" );
            replace_all( str, ",", "%2C" );
            break;
    }
    return str;
}

/**
 * Escape special chars in github action command messages.
 * See https://github.com/actions/toolkit/blob/main/packages/core/src/command.ts
 */
static std::string escape_data( std::string str )
{
    switch( error_log_format ) {
        case error_log_format_t::human_readable:
            break;
        case error_log_format_t::github_action:
            replace_all( str, "%", "%25" );
            // NOLINTNEXTLINE(cata-text-style)
            replace_all( str, "\r", "%0D" );
            replace_all( str, "\n", "%0A" );
            break;
    }
    return str;
}

namespace
{

auto source_name( const shared_ptr_fast<std::string> &path ) -> std::string
{
    return escape_property( path ? normalize_relative_path( *path ) : "<unknown source file>" );
}

/// "name:line:column" of `byte` in `text`, or the form of GitHub annotations.
auto source_position( const std::string &name, const std::string_view text,
                      const int byte ) -> std::string
{
    auto line = 1;
    auto column = 1;
    for( auto i = size_t{ 0 }; static_cast<int>( i ) < byte && i < text.size(); ++i ) {
        if( text[i] == '\r' || text[i] == '\n' ) {
            column = 1;
            ++line;
            if( text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n' ) {
                ++i;
            }
        } else {
            ++column;
        }
    }
    switch( error_log_format ) {
        case error_log_format_t::human_readable:
            break;
        case error_log_format_t::github_action:
            return "file=" + name + ",line=" + std::to_string( line ) + ",col=" +
                   std::to_string( column );
    }
    return name + ":" + std::to_string( line ) + ":" + std::to_string( column );
}

auto error_header( const std::string &position ) -> std::string
{
    switch( error_log_format ) {
        case error_log_format_t::human_readable:
            break;
        case error_log_format_t::github_action:
            return "::error " + position + "::";
    }
    return "Json error: " + position + ": ";
}

/// The start of the line `max_lines` lines up from byte `p`, looking back at most 240 bytes.
auto rewind( const std::string_view text, size_t p, const int max_lines ) -> size_t
{
    if( p == 0 ) {
        return 0;
    }
    const auto ch = [&]( const size_t i ) {
        return i < text.size() ? text[i] : '\0';
    };
    --p;
    auto lines_found = 0;
    for( auto i = 0; i < 240; ++i ) {
        if( ch( p ) == '\n' ) {
            ++lines_found;
            if( p > 0 && ch( p - 1 ) == '\r' ) {
                --p;
            }
        } else if( ch( p ) == '\r' ) {
            ++lines_found;
        }
        if( lines_found == max_lines ) {
            // don't include the last \n or \r
            if( ch( p ) == '\r' && ch( p + 1 ) == '\n' ) {
                ++p;
            }
            return p + 1;
        }
        if( p == 0 ) {
            return 0;
        }
        --p;
    }
    return p;
}

/// The message for an error with a few lines of context around it.
struct error_context_text {
    std::string message;
    /// Whether a stream reader that prints the context reads past the end of the text. Such a
    /// reader fails and stays failed after the error.
    bool reads_past_end = false;
};

/// The message for an error at byte `p` of `text`, with a few lines of context around it.
auto error_context( const std::string &message, const std::string_view text,
                    const size_t p ) -> error_context_text
{
    auto err = message + "\n\n";
    auto it = rewind( text, p, 3 );
    for( ; it < p && ( text[it] == '\r' || text[it] == '\n' ); ++it ) {
        // skip starting newlines
    }
    for( ; it < p; ++it ) {
        if( text[it] == '\r' ) {
            err += '\n';
            if( it + 1 < p && text[it + 1] == '\n' ) {
                ++it;
            }
        } else {
            err += text[it];
        }
    }
    if( p < text.size() && !is_json_whitespace( text[p] ) ) {
        err += text[p];
    }
    // display a pointer to the position
    const auto line_start = rewind( text, p, 1 );
    err += '\n';
    err.append( p - line_start, ' ' );
    err += "^\n";
    // if that wasn't the end of the line, continue underneath pointer
    auto next = p + 1;
    if( p < text.size() && text[p] == '\r' ) {
        if( next < text.size() && text[next] == '\n' ) {
            ++next;
        }
    } else if( p < text.size() && text[p] != '\n' && next < text.size() && text[next] != '\r' &&
               text[next] != '\n' ) {
        err.append( p - line_start + 1, ' ' );
    }
    // print the next couple lines as well, until a stream reader would look at the end
    auto reads_past_end = p >= text.size();
    auto at_end = reads_past_end || ( text[p] != '\n' && next >= text.size() );
    for( auto i = 0, line_count = 0; !at_end && line_count < 3 && i < 240; ++i ) {
        if( next >= text.size() ) {
            reads_past_end = true;
            break;
        }
        auto c = text[next++];
        if( c == '\r' || c == '\n' ) {
            ++line_count;
            if( c == '\r' ) {
                at_end = next >= text.size();
                next += !at_end && text[next] == '\n';
            }
            c = '\n';
        }
        err += c;
    }
    if( err.back() != '\n' ) {
        err.push_back( '\n' );
    }
    return { .message = err, .reads_past_end = reads_past_end };
}

} // namespace

/* error display */

// WARNING: for occasional use only.
auto JsonIn::line_number( int offset_modifier ) -> std::string
{
    const auto name = source_name( path );
    if( eof || fail ) {
        const auto *const line = eof ? "EOF" : "???";
        switch( error_log_format ) {
            case error_log_format_t::human_readable:
                return name + ":" + line;
            case error_log_format_t::github_action:
                return "file=" + name + ",line=" + line;
        }
    }
    return source_position( name, doc->text, byte_offset( *doc, pos ) + offset_modifier );
}

void JsonIn::warn( const std::string &message, int offset, bool debug )
{
    try {
        error( message, offset );
    } catch( const JsonError &e ) {
        debugmsg_of( debug ? DL::Debug : DL::Error, "%s", e.what() );
    }
}

void JsonIn::error( const std::string &message, int offset )
{
    if( !doc->error.empty() ) {
        error_at_byte( doc->error, static_cast<int>( doc->error_offset ) );
    }
    // Past the end of the text or after a failed seek, there is no context to show.
    if( eof || fail ) {
        throw JsonError( error_header( line_number( offset ) ) + escape_data( message ) );
    }
    error_at_byte( message, byte_offset( *doc, pos ) + offset );
}

auto JsonIn::error_at_byte( const std::string &message, const int byte ) -> void
{
    // Move to the end, so that reading does not continue from the incorrect location. The calling
    // code of json error methods is supposed to restore the location if it wishes to recover from
    // the error.
    const auto &text = doc->text;
    const auto p = static_cast<size_t>( std::clamp( byte, 0, static_cast<int>( text.size() ) ) );
    const auto context = error_context( message, text, p );
    pos = end_pos( *doc );
    eof = false;
    fail = context.reads_past_end;
    throw JsonError( error_header( source_position( source_name( path ), text, byte ) ) +
                     escape_data( context.message ) );
}

void JsonIn::string_error( const std::string &message, const int offset )
{
    if( test_string() ) {
        // Move past `offset` characters or escapes of the string, or past its closing quote.
        const auto &text = doc->text;
        auto byte = static_cast<size_t>( byte_offset( *doc, pos ) ) + 1;
        for( auto i = 0; i < offset && byte < text.size(); ++i ) {
            const auto c = static_cast<unsigned char>( text[byte] );
            if( c == '"' ) {
                ++byte;
                break;
            }
            byte += c == '\\' ? ( text[byte + 1] == 'u' ? 6 : 2 ) :
                    c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        }
        error_at_byte( message, static_cast<int>( byte ) - 1 );
    }
    error( message, -1 );
}

auto JsonIn::error_or_false( bool throw_, const std::string &message ) -> bool
{
    if( throw_ ) {
        error( message );
    }
    return false;
}

auto JsonIn::substr( const int from, const int to ) -> std::string
{
    const auto first = byte_offset( *doc, from );
    const auto last = byte_offset( *doc, to );
    // Stop after the returned text.
    pos = to < 0 || to > end_pos( *doc ) ? end_pos( *doc ) : to;
    eof = false;
    fail = false;
    return doc->text.substr( first, std::max( last - first, 0 ) );
}

JsonOut::JsonOut( std::ostream &s, bool pretty, int depth ) :
    stream( &s ), pretty_print( pretty ), indent_level( depth )
{
    // ensure consistent and locale-independent formatting of numerals
    stream->imbue( std::locale::classic() );
    stream->setf( std::ios_base::showpoint );
    stream->setf( std::ios_base::dec, std::ostream::basefield );

    /*
     * commented out to stop it from writing doubles/floats it can't parse back
     * like 54696394524485867741542555987381396439624664800566192243134814355318004424435928931463872556597877428236578712370545239603438011686357686626341989342609988250274471275461834399704797104579286662369597085437097735427176009798232582855542740026820932997238901947368886937780653608615767489758455266771331973120
     * aka 5.469639452448587e+307
     * fixed / scientific is now handled when writing the value
     * if it would be larger than 15 digits, it's written as scientific
     */
    // stream->setf( std::ios_base::fixed, std::ostream::floatfield );

    // automatically stringify bool to "true" or "false"
    stream->setf( std::ios_base::boolalpha );
}

int JsonOut::tell()
{
    return stream->tellp();
}

void JsonOut::seek( int pos )
{
    stream->clear();
    stream->seekp( pos );
    need_separator = false;
}

void JsonOut::write_indent()
{
    std::fill_n( std::ostream_iterator<char>( *stream ), indent_level * 2, ' ' );
}

void JsonOut::write_separator()
{
    if( !need_separator ) {
        return;
    }
    stream->put( ',' );
    if( pretty_print ) {
        // Wrap after seperator between objects and between members of top-level objects.
        if( indent_level < 2 || need_wrap.back() ) {
            stream->put( '\n' );
            write_indent();
        } else {
            // Otherwise pad after commas.
            stream->put( ' ' );
        }
    }
    need_separator = false;
}

void JsonOut::write_member_separator()
{
    if( pretty_print ) {
        stream->write( ": ", 2 );
    } else {
        stream->put( ':' );
    }
    need_separator = false;
}

void JsonOut::start_pretty()
{
    if( pretty_print ) {
        indent_level += 1;
        // Wrap after top level object and array opening.
        if( indent_level < 2 || need_wrap.back() ) {
            stream->put( '\n' );
            write_indent();
        } else {
            // Otherwise pad after opening.
            stream->put( ' ' );
        }
    }
}

void JsonOut::end_pretty()
{
    if( pretty_print ) {
        indent_level -= 1;
        // Wrap after ending top level array and object.
        // Also wrap in the special case of exiting an array containing an object.
        if( indent_level < 1 || need_wrap.back() ) {
            stream->put( '\n' );
            write_indent();
        } else {
            // Otherwise pad after ending.
            stream->put( ' ' );
        }
    }
}

void JsonOut::start_object( bool wrap )
{
    if( need_separator ) {
        write_separator();
    }
    stream->put( '{' );
    need_wrap.push_back( wrap );
    start_pretty();
    need_separator = false;
}

void JsonOut::end_object()
{
    end_pretty();
    need_wrap.pop_back();
    stream->put( '}' );
    need_separator = true;
}

void JsonOut::start_array( bool wrap )
{
    if( need_separator ) {
        write_separator();
    }
    stream->put( '[' );
    need_wrap.push_back( wrap );
    start_pretty();
    need_separator = false;
}

void JsonOut::end_array()
{
    end_pretty();
    need_wrap.pop_back();
    stream->put( ']' );
    need_separator = true;
}

void JsonOut::write_null()
{
    if( need_separator ) {
        write_separator();
    }
    stream->write( "null", 4 );
    need_separator = true;
}

void JsonOut::write( const std::string &val )
{
    if( need_separator ) {
        write_separator();
    }
    stream->put( '"' );
    for( const auto &i : val ) {
        unsigned char ch = i;
        if( ch == '"' ) {
            stream->write( "\\\"", 2 );
        } else if( ch == '\\' ) {
            stream->write( "\\\\", 2 );
        } else if( ch == '/' ) {
            // don't technically need to escape this
            stream->put( '/' );
        } else if( ch == '\b' ) {
            stream->write( "\\b", 2 );
        } else if( ch == '\f' ) {
            stream->write( "\\f", 2 );
        } else if( ch == '\n' ) {
            stream->write( "\\n", 2 );
        } else if( ch == '\r' ) {
            stream->write( "\\r", 2 );
        } else if( ch == '\t' ) {
            stream->write( "\\t", 2 );
        } else if( ch < 0x20 ) {
            // convert to "\uxxxx" unicode escape
            stream->write( "\\u00", 4 );
            stream->put( ( ch < 0x10 ) ? '0' : '1' );
            char remainder = ch & 0x0F;
            if( remainder < 0x0A ) {
                stream->put( '0' + remainder );
            } else {
                stream->put( 'A' + ( remainder - 0x0A ) );
            }
        } else {
            stream->put( ch );
        }
    }
    stream->put( '"' );
    need_separator = true;
}

template<size_t N>
void JsonOut::write( const std::bitset<N> &b )
{
    if( need_separator ) {
        write_separator();
    }
    std::string converted = b.to_string();
    stream->put( '"' );
    for( auto &i : converted ) {
        unsigned char ch = i;
        stream->put( ch );
    }
    stream->put( '"' );
    need_separator = true;
}

void JsonOut::write( const JsonSerializer &thing )
{
    if( need_separator ) {
        write_separator();
    }
    thing.serialize( *this );
    need_separator = true;
}

void JsonOut::member( const std::string &name )
{
    write( name );
    write_member_separator();
}

void JsonOut::null_member( const std::string &name )
{
    member( name );
    write_null();
}

JsonError::JsonError( const std::string &msg )
    : std::runtime_error( msg )
{
}

std::ostream &operator<<( std::ostream &stream, const JsonError &err )
{
    return stream << err.what();
}

// Need to instantiate those template to make them available for other compilation units.
// Currently only bitsets of size 12 are loaded / stored, if you need other sizes, either explicitly
// instantiate them here, or move the templated read/write functions into the header.
template void JsonOut::write<12>( const std::bitset<12> & );
template bool JsonIn::read<12>( std::bitset<12> &, bool throw_on_error );

JsonIn &JsonValue::seek() const
{
    jsin_.seek( pos_ );
    return jsin_;
}

JsonValue JsonObject::get_member( const std::string &name ) const
{
    const auto iter = find_member( name );
    if( !jsin || iter == positions.end() ) {
        throw_error( "missing required field \"" + name + "\" in object: " + str() );
    }
    iter->visited = true;
    return JsonValue( *jsin, iter->offset );
}
