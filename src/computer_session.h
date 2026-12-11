#pragma once

#include <string>
#include <utility>
#include <vector>

#include "computer.h"
#include "cursesdef.h"

class Character;
class mission;

class computer_session
{
    public:
        computer_session( computer &comp );

        /** Handles player use of a computer */
        auto use() -> void;

        /// Runs `game.computer_functions[action]`, then spends the base 30 moves if it ran.
        auto activate_function( const std::string &action ) -> void;
        /// Runs `game.computer_failure_functions[action]`.
        auto activate_failure( const std::string &action ) -> void;

        /// Terminal output for the Lua actions. Text is printed as is, without formatting.
        auto reset_terminal() -> void;
        auto print_newline() -> void;
        auto print_gibberish_line() -> void;
        auto print_line( const std::string &text ) -> void;
        /// Like print_line, but in red.
        auto print_error( const std::string &text ) -> void;
        /// Wraps and prints a block of text with a 1-space indent.
        auto print_text( const std::string &text ) -> void;
        /// Prints the text and waits for Y/N/Q. Returns true for yes.
        auto query_bool( const std::string &text ) -> bool;
        /// Prints the text and waits for any key.
        auto query_any( const std::string &text ) -> void;
        /// Waits for any key without new output.
        auto query_any() -> void;
        /// Draws the terminal now, for output shown before a slow step.
        auto redraw() -> void;

        auto get_alerts() const -> int;
        auto set_alerts( int alerts ) -> void;
        /// The mission this computer belongs to, or nullptr.
        auto get_mission() const -> mission *; // *NOPAD*
        auto add_option( const std::string &name, const std::string &action, int security ) -> void;
        auto remove_option( const std::string &action ) -> void;
        auto clear_options() -> void;
        auto add_failure( const std::string &action ) -> void;
        /// Security level of the login. 0 means no hacking is needed. Each option has its own.
        auto get_security() const -> int;
        auto set_security( int security ) -> void;

    private:
        computer &comp;
        // Output window. This class assumes win's size does not change.
        catacurses::window win;
        const int left;
        const int top;
        const int width;
        const int height;
        std::vector<std::pair<int, std::string>> lines;

        /** Returns true if the player successfully hacks the computer. Security = -1 defaults to
         *  the main system security. */
        auto hack_attempt( Character &who, int Security = -1 ) -> bool;
        /// Returns `security` plus 2 for each alert raised on this computer. The hack uses this value.
        auto effective_security( int security ) const -> int;
        /// Prints an error if the player can never pass a hack against `security`, even with the best rolls.
        /// Pass the security level without alerts. This function adds the alerts.
        auto warn_if_unhackable( const Character &who, int security ) -> void;

        // Generally called when we fail a hack attempt
        auto activate_random_failure() -> void;

        // Actually displaying the terminal window
        auto refresh() -> void;
        auto print_indented_line( int indent, int text_width, const std::string &text ) -> void;
        enum class ynq {
            yes,
            no,
            quit,
        };
        auto query_ynq( const std::string &text ) -> ynq;
};
