#pragma once

#include "math/point_traits.h"

struct point;
struct tripoint;

struct rl_vec2d {
    static constexpr int dimension = 2;
    float x;
    float y;

    explicit rl_vec2d(float x = 0, float y = 0): x(x), y(y) {}
    template <typename Point, typename Traits = point_traits<Point>>
    constexpr explicit rl_vec2d(const Point& p)
        : x(Traits::x(p)),
          y(Traits::y(p)) {}

    auto magnitude() const -> float;
    auto normalized() const -> rl_vec2d;
    auto rotated(float angle) const -> rl_vec2d;
    auto dot_product(const rl_vec2d& v) const -> float;
    auto is_null() const -> bool;

    auto as_point() const -> point;

    // scale.
    auto operator*(float rhs) const -> rl_vec2d;
    auto operator/(float rhs) const -> rl_vec2d;
    // subtract
    auto operator-(const rl_vec2d& rhs) const -> rl_vec2d;
    // unary negation
    auto operator-() const -> rl_vec2d;
    auto operator+(const rl_vec2d& rhs) const -> rl_vec2d;
};

struct rl_vec3d {
    static constexpr int dimension = 3;
    float x;
    float y;
    float z;

    constexpr explicit rl_vec3d(float x = 0, float y = 0, float z = 0): x(x), y(y), z(z) {}
    template <typename Point, typename Traits = point_traits<Point>>
    constexpr explicit rl_vec3d(const Point& p)
        : x(Traits::x(p)),
          y(Traits::y(p)),
          z(Traits::z(p)) {}

    auto magnitude() const -> float;
    auto normalized() const -> rl_vec3d;
    auto rotated(float angle) const -> rl_vec3d;
    auto dot_product(const rl_vec3d& v) const -> float;
    auto cross_product(const rl_vec3d& v) const -> rl_vec3d;
    auto is_null() const -> bool;

    auto as_point() const -> tripoint;

    // scale.
    constexpr auto operator*(float rhs) const -> rl_vec3d {
        rl_vec3d ret;
        ret.x = x * rhs;
        ret.y = y * rhs;
        ret.z = z * rhs;
        return ret;
    }
    constexpr auto operator/(float rhs) const -> rl_vec3d {
        rl_vec3d ret;
        ret.x = x / rhs;
        ret.y = y / rhs;
        ret.z = z / rhs;
        return ret;
    }
    // subtract
    constexpr auto operator-(const rl_vec3d& rhs) const -> rl_vec3d {
        rl_vec3d ret;
        ret.x = x - rhs.x;
        ret.y = y - rhs.y;
        ret.z = z - rhs.z;
        return ret;
    }
    // unary negation
    constexpr auto operator-() const -> rl_vec3d {
        rl_vec3d ret;
        ret.x = -x;
        ret.y = -y;
        ret.z = -z;
        return ret;
    }
    constexpr auto operator+(const rl_vec3d& rhs) const -> rl_vec3d {
        rl_vec3d ret;
        ret.x = x + rhs.x;
        ret.y = y + rhs.y;
        ret.z = z + rhs.z;
        return ret;
    }
    friend constexpr auto operator==(const rl_vec3d& a, const rl_vec3d& b) -> bool {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }
    friend constexpr auto operator!=(const rl_vec3d& a, const rl_vec3d& b) -> bool {
        return !(a == b);
    }
    friend constexpr auto operator<(const rl_vec3d& a, const rl_vec3d& b) -> bool {
        if (a.x != b.x) { return a.x < b.x; }
        if (a.y != b.y) { return a.y < b.y; }
        if (a.z != b.z) { return a.z < b.z; }
        return false;
    }
};
