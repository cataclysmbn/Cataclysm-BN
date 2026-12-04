#pragma once

#include <memory>

template <typename T> class location;

template <typename T> class detached_ptr;

template <typename T, bool error_if_null = true> class location_ptr {
private:
    friend detached_ptr<T>;
    friend location_ptr<T, !error_if_null>;
    T* ptr = nullptr;
    std::unique_ptr<location<T>> loc;

    void update_location();

    void unset_location();

public:
    location_ptr(location<T>* loc);
    location_ptr(const location_ptr&) = delete;
    location_ptr(location_ptr&&) noexcept;
    auto operator=(location_ptr<T, error_if_null>&) -> location_ptr& = delete;

    auto operator=(detached_ptr<T>&& source) -> location_ptr<T, error_if_null>&;
    auto operator=(location_ptr<T, true>&& source) -> location_ptr<T, error_if_null>&;
    auto operator=(location_ptr<T, false>&& source) -> location_ptr<T, error_if_null>&;

    ~location_ptr();

    auto swap(detached_ptr<T>&& with) -> detached_ptr<T>;

    auto release() -> detached_ptr<T>;

    auto get() const -> T*;

    explicit operator bool() const;

    auto operator!() const -> bool;

    auto operator*() const -> T&;

    auto operator->() const -> T*;

    auto operator==(const T& against) const -> bool;

    auto operator==(const T* against) const -> bool;

    template <typename U> auto operator!=(const U against) const -> bool;

    /** this is needed until vehicles are GOs */
    void init_location(location<T>* loc);
    void set_loc_hack(location<T>* loc);
    auto get_loc_hack() const -> location<T>*;
};
