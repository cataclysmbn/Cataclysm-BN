#pragma once

#include "math/coordinates.h"
#include "utils/detached_ptr.h"
#include "utils/type_id.h"

#include <functional>
#include <memory>
#include <vector>

template <typename T> class location;

class item;

template <typename T> class location_vector;

// TODO!: This should probably just be a static swap now and leave the std version alone.
namespace std {
template <typename T> void swap(location_vector<T>& lhs, location_vector<T>& rhs) noexcept;
} // namespace std

template <typename T> class location_vector {
private:
    std::unique_ptr<location<T>> loc;
    std::vector<T*> contents;
    bool destroyed = false;

    template <typename U>
    friend void std::swap(location_vector<U>& lhs, location_vector<U>& rhs) noexcept;

public:
    struct const_iterator;
    struct iterator {
    public:
        friend const_iterator;
        friend location_vector;
        using iterator_category = std::random_access_iterator_tag;
        using difference_type = std::ptrdiff_t;
        using value_type = T*;
        using pointer = T**;
        using reference = T*&;

        iterator();
        iterator(typename std::vector<T*>::iterator it, const location_vector<T>& home);
        iterator(const iterator& source);
        iterator(iterator&& source) noexcept;
        auto operator=(const iterator& source) -> iterator&;
        auto operator=(iterator&& source) noexcept -> iterator&;

        auto operator*() const -> reference { return *it; }
        auto operator->() -> pointer { return &*it; }

        auto operator++() -> iterator& {
            it++;
            return *this;
        }

        auto operator--() -> iterator& {
            it--;
            return *this;
        }

        auto operator++(int) -> iterator {
            iterator tmp = *this;
            ++(*this);
            return tmp;
        }
        auto operator--(int) -> iterator {
            iterator tmp = *this;
            --(*this);
            return tmp;
        }

        auto operator+=(difference_type t) -> iterator& {
            it += t;
            return *this;
        }

        auto operator-=(difference_type t) -> iterator& {
            it -= t;
            return *this;
        }

        auto operator-(const iterator& rhs) const -> difference_type { return it - rhs.it; }

        friend auto operator+(difference_type n, const iterator& term) -> iterator {
            return term + n;
        }

        friend auto operator+(const iterator& term, difference_type n) -> iterator {
            return iterator(term.it + n, *term.home);
        }

        friend auto operator-(const iterator& term, difference_type n) -> iterator {
            return iterator(term.it - n, *term.home);
        }

        friend auto operator==(const iterator& a, const iterator& b) -> bool {
            return a.it == b.it;
        };
        friend auto operator!=(const iterator& a, const iterator& b) -> bool {
            return a.it != b.it;
        };

        friend auto operator<(const iterator& a, const iterator& b) -> bool { return a.it < b.it; };
        friend auto operator<=(const iterator& a, const iterator& b) -> bool {
            return a.it <= b.it;
        };
        friend auto operator>(const iterator& a, const iterator& b) -> bool { return a.it > b.it; };
        friend auto operator>=(const iterator& a, const iterator& b) -> bool {
            return a.it >= b.it;
        };

    private:
        typename std::vector<T*>::iterator it;
        const location_vector<T>* home = nullptr;
    };

    struct const_iterator {
    public:
        friend iterator;
        friend location_vector;
        using iterator_category = std::random_access_iterator_tag;
        using difference_type = std::ptrdiff_t;
        using value_type = T* const;
        using pointer = T* const*;
        using reference = T* const&;

        const_iterator();
        const_iterator(typename std::vector<T*>::const_iterator it, const location_vector<T>& home);
        const_iterator(const iterator& source);
        const_iterator(iterator&& source);
        const_iterator(const const_iterator& source);
        const_iterator(const_iterator&& source) noexcept;
        auto operator=(const const_iterator& source) -> const_iterator&;
        auto operator=(const_iterator&& source) noexcept -> const_iterator&;

        auto operator*() const -> reference { return *it; }
        auto operator->() -> pointer { return &*it; }

        auto operator++() -> const_iterator& {
            it++;
            return *this;
        }

        auto operator--() -> const_iterator& {
            it--;
            return *this;
        }

        auto operator++(int) -> const_iterator {
            const_iterator tmp = *this;
            ++(*this);
            return tmp;
        }
        auto operator--(int) -> const_iterator {
            const_iterator tmp = *this;
            --(*this);
            return tmp;
        }

        auto operator+=(difference_type t) -> const_iterator& {
            it += t;
            return *this;
        }

        auto operator-=(difference_type t) -> const_iterator& {
            it -= t;
            return *this;
        }

        auto operator-(const const_iterator& rhs) const -> difference_type { return it - rhs.it; }

        friend auto operator+(difference_type n, const const_iterator& term) -> const_iterator {
            return term + n;
        }

        friend auto operator+(const const_iterator& term, difference_type n) -> const_iterator {
            return const_iterator(term.it + n, *term.home);
        }

        friend auto operator-(const const_iterator& term, difference_type n) -> const_iterator {
            return const_iterator(term.it - n, *term.home);
        }

        friend auto operator==(const const_iterator& a, const const_iterator& b) -> bool {
            return a.it == b.it;
        };
        friend auto operator!=(const const_iterator& a, const const_iterator& b) -> bool {
            return a.it != b.it;
        };

        friend auto operator<(const const_iterator& a, const const_iterator& b) -> bool {
            return a.it < b.it;
        };
        friend auto operator<=(const const_iterator& a, const const_iterator& b) -> bool {
            return a.it <= b.it;
        };
        friend auto operator>(const const_iterator& a, const const_iterator& b) -> bool {
            return a.it > b.it;
        };
        friend auto operator>=(const const_iterator& a, const const_iterator& b) -> bool {
            return a.it >= b.it;
        };

    private:
        typename std::vector<T*>::const_iterator it;
        const location_vector<T>* home;
    };
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    location_vector() = default;
    location_vector(location<T>* loc);
    location_vector(location<T>* loc, std::vector<detached_ptr<T>>& from);
    location_vector(location_vector&&) = delete;
    auto operator=(location_vector&&) noexcept -> location_vector&;

    ~location_vector();

    auto get_location() const -> location<T>*;

    void push_back(detached_ptr<T>&& obj);
    auto size() const -> size_t;
    auto empty() const -> bool;
    auto back() const -> T*;
    auto front() const -> T*;
    auto remove(T*) -> detached_ptr<T>;
    auto as_vector() const -> const std::vector<T*>&;

    auto erase(const_iterator it, detached_ptr<T>* out = nullptr) -> iterator;
    auto insert(iterator it, detached_ptr<T>&& obj) -> iterator;

    auto insert(
        iterator it, typename std::vector<detached_ptr<T>>::iterator start,
        typename std::vector<detached_ptr<T>>::iterator end) -> iterator;
    auto begin() const -> const_iterator;
    auto end() const -> const_iterator;
    auto begin() -> iterator;
    auto end() -> iterator;
    auto rbegin() const -> const_reverse_iterator;
    auto rend() const -> const_reverse_iterator;
    auto crbegin() const -> const_reverse_iterator;
    auto crend() const -> const_reverse_iterator;
    auto rbegin() -> reverse_iterator;
    auto rend() -> reverse_iterator;
    auto cbegin() const -> const_iterator;
    auto cend() const -> const_iterator;
    auto clear() -> std::vector<detached_ptr<T>>;

    void remove_with(std::function<detached_ptr<T>(detached_ptr<T>&&)> cb);

    void move_by(const tripoint_rel_ms& offset);

    void set_dimension(const dimension_id& dim);

    void init_location(location<T>* new_loc);

    /** this is needed until vehicles are GOs */
    void set_loc_hack(location<T>* loc);

    void on_destroy();
};
