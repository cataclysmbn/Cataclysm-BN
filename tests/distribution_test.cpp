#include "catch/catch.hpp"
#include "math/distribution.h"
#include "utils/json.h"

#include <sstream>

TEST_CASE("poisson_distribution", "[distribution]") {
    std::string s = R"({ "poisson": 10 })";
    std::istringstream is(s);
    JsonIn jin(is);
    int_distribution d;
    d.deserialize(jin);

    CHECK(d.description() == "Poisson(10)");
    CHECK(d.minimum() == 0);
}
