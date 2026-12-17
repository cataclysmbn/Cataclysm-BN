#pragma once

#include <cstdint>

/* Get character width in columns.  See wcwidth.cpp for details.
 */
auto mk_wcwidth(uint32_t ucs) -> int;
