#include "catch/catch.hpp"

#if defined(CATA_SDL)
#    include "../src/compute/gpu_platform.h"

/// Checks the keep-or-drop decision of cata_gpu::keep_device() for each input combination.
/// With compute acceleration `auto`, a device that cannot use the compute shaders must be
/// dropped so the game uses the CPU. A required GPU backend keeps the device. The test calls
/// keep_device() with usable and unusable shaders, with and without a required GPU backend.
/// It does not run cata_gpu::init().
TEST_CASE(
    "drops_gpu_device_only_when_shaders_are_unusable_and_no_gpu_backend_is_required", "[compute]") {
    SECTION("keeps the device when the shaders are usable, in every mode") {
        CHECK(cata_gpu::keep_device(true, false));
        CHECK(cata_gpu::keep_device(true, true));
    }
    SECTION("drops the device when the shaders are unusable and no GPU backend is required") {
        CHECK_FALSE(cata_gpu::keep_device(false, false));
    }
    SECTION("keeps the device when the shaders are unusable and a GPU backend is required") {
        CHECK(cata_gpu::keep_device(false, true));
    }
}
#endif
