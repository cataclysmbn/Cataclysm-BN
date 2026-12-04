#pragma once

/** Used as a default filter in various functions */
template <typename T> auto return_true(const T&) -> bool { return true; }
