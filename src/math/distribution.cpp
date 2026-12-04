#include "math/distribution.h"

#include "math/rng.h"
#include "utils/json.h"

#include <random>

struct int_distribution_impl {
    virtual ~int_distribution_impl() = default;
    virtual auto minimum() const -> int = 0;
    virtual auto sample(int scale = 1) -> int = 0;
    virtual auto description() const -> std::string = 0;
};

struct fixed_distribution: int_distribution_impl {
    int value;

    explicit fixed_distribution(int v): value(v) {}

    auto minimum() const -> int override { return value; }

    auto sample(int scale) -> int override { return value * scale; }

    auto description() const -> std::string override { return string_format("Fixed(%d)", value); }
};

struct range_distribution: int_distribution_impl {
    int min;
    int max;

    explicit range_distribution(int min, int max): min(min), max(max) {}

    auto minimum() const -> int override { return std::min(min, max); }

    auto sample(int scale) -> int override { return rng(min * scale, max * scale); }

    auto description() const -> std::string override {
        return string_format("Range(%d - %d)", min, max);
    }
};

struct poisson_distribution: int_distribution_impl {
    double mean;

    explicit poisson_distribution(double mean): mean(mean) {}

    auto minimum() const -> int override { return 0; }

    auto sample(int scale) -> int override {
        std::poisson_distribution<int> dist(mean * scale);
        return dist(rng_get_engine());
    }

    auto description() const -> std::string override {
        std::poisson_distribution<int> dist(mean);
        return string_format("Poisson(%.0f)", dist.mean());
    }
};

struct chance_distribution: int_distribution_impl {
    double chance;

    explicit chance_distribution(double chance): chance(chance) {}

    auto minimum() const -> int override { return 0; }

    auto sample(int scale) -> int override { return (chance * scale) >= rng_float(0, 1) ? 1 : 0; }

    auto description() const -> std::string override {
        return string_format("Chance(%.2f)", chance);
    }
};

int_distribution::int_distribution(): impl_(make_shared_fast<fixed_distribution>(0)) {}

int_distribution::int_distribution(int v): impl_(make_shared_fast<fixed_distribution>(v)) {}

auto int_distribution::minimum() const -> int { return impl_->minimum(); }

auto int_distribution::sample(int scale) const -> int { return impl_->sample(scale); }

auto int_distribution::description() const -> std::string { return impl_->description(); }

void int_distribution::deserialize(JsonIn& jsin) {
    if (jsin.test_int()) {
        int v = jsin.get_int();
        impl_ = make_shared_fast<fixed_distribution>(v);
    } else if (jsin.test_object()) {
        JsonObject jo = jsin.get_object();
        if (jo.has_member("poisson")) {
            double mean = jo.get_float("poisson", true);
            impl_ = make_shared_fast<poisson_distribution>(mean);
        } else if (jo.has_member("chance")) {
            double chance = jo.get_float("chance", true);
            impl_ = make_shared_fast<chance_distribution>(chance);
        } else {
            jo.throw_error(R"(Expected "poisson" member)");
        }
    } else if (jsin.test_array()) {
        JsonArray ja = jsin.get_array();
        if (ja.size() != 2) { ja.throw_error("Range should be in format [min, max]."); }
        impl_ = make_shared_fast<range_distribution>(ja.get_int(0), ja.get_int(1));
    } else {
        jsin.error("expected number, array, or object");
    }
}
