#pragma once

#include "utils/memory_fast.h"

#include <string>

class JsonIn;

struct int_distribution_impl;

// This represents a probability distribution over the integers, which is
// abstract and can be read from a JSON definition
class int_distribution {
public:
    int_distribution();
    explicit int_distribution(int value);

    auto minimum() const -> int;
    auto sample(int scale = 1) const -> int;
    auto description() const -> std::string;

    void deserialize(JsonIn&);

private:
    shared_ptr_fast<int_distribution_impl> impl_;
};
