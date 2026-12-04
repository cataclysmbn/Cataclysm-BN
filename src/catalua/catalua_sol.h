#pragma once

#ifdef __clang__
#    pragma clang diagnostic push
#    pragma clang diagnostic ignored "-Wold-style-cast"
#    pragma clang diagnostic ignored "-Wmissing-noreturn"
#    pragma clang diagnostic ignored "-Wzero-as-null-pointer-constant"
#endif
#if defined(__GNUC__) && !defined(__clang__)
#    pragma GCC diagnostic push
#    pragma GCC diagnostic ignored "-Warray-bounds"
#endif

#define CATALUA_SOL_WRAPPED

#include "sol/sol.hpp"

#undef CATALUA_SOL_WRAPPED

#include "utils/detached_ptr.h"
template <typename T> struct sol::unique_usertype_traits<detached_ptr<T>> {
    using type = T;
    using actual_type = detached_ptr<T>;
    static constexpr bool value = true;
    static auto is_null(const actual_type& ptr) -> bool { return ptr == nullptr; }
    static auto get(const actual_type& ptr) -> type* { return ptr.get(); }
};

#ifdef __clang__
#    pragma clang diagnostic pop
#endif
#if defined(__GNUC__) && !defined(__clang__)
#    pragma GCC diagnostic pop
#endif
