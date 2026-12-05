#pragma once

template <typename T> class game_object;
template <typename T, bool error_if_null> class location_ptr;
template <typename T> class location_vector;
template <typename T> class location_visitable;
class location_inventory;

template <typename T> class detached_ptr {
private:
    friend T;
    friend game_object<T>;
    friend location_ptr<T, true>;
    friend location_ptr<T, false>;
    friend location_vector<T>;
    friend location_inventory;
    friend location_visitable<location_inventory>;
    T* ptr = nullptr;

public:
    detached_ptr();
    detached_ptr(detached_ptr&& source) noexcept;
    auto operator=(detached_ptr&& source) noexcept -> detached_ptr<T>&;

    detached_ptr(const detached_ptr&) = delete;
    auto operator=(const detached_ptr&) -> detached_ptr<T>& = delete;

    explicit detached_ptr(location_ptr<T, true>&& loc);
    explicit detached_ptr(location_ptr<T, false>&& loc);
    ~detached_ptr();

    auto get() const -> T*;

    explicit operator bool() const;
    auto operator!() const -> bool;
    auto operator*() const -> T&;
    auto operator->() const -> T*;
    auto operator==(const T& against) const -> bool;
    auto operator==(const T* against) const -> bool;
    template <typename U> auto operator!=(const U against) const -> bool;

private:
    explicit detached_ptr(T* obj);
    auto release() -> T*;
};
