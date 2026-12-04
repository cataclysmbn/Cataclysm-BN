#pragma once

#include "utils/enum_traits.h"

#include <cstddef>
#include <utility>

template <typename E> constexpr auto num_enum_values() -> size_t {
    return static_cast<size_t>(enum_traits<E>::last);
}

template <typename E, size_t... I>
auto all_enum_values_helper(std::index_sequence<I...>)
    -> const std::array<E, num_enum_values<E>()>& {
    static constexpr std::array<E, num_enum_values<E>()> result{static_cast<E>(I)...};
    return result;
}

template <typename E> auto all_enum_values() -> const std::array<E, num_enum_values<E>()>& {
    return all_enum_values_helper<E>(std::make_index_sequence<num_enum_values<E>()>{});
}
