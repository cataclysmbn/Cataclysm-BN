#pragma once
#include <optional>
#include <string_view>

namespace preload_config
{

enum class compute_accel : int {
    auto_select,
    cpu,
    gpu,
    gpu_software,
};

enum class tristate : int {
    auto_select,
    enable,
    disable
};

auto load()  -> void;
auto save()  -> void;

auto get_compute_accel()                -> compute_accel;
auto set_compute_accel( compute_accel ) -> void;
/// While set, get_compute_accel() gives this value. set_compute_accel() then changes the value
/// that applies once the override is cleared with std::nullopt. A replay uses it to keep CPU
/// compute.
auto override_compute_accel( std::optional<compute_accel> ) -> void;

auto get_gpu_backend_override()                   -> std::string_view;
auto set_gpu_backend_override( std::string_view ) -> void;

auto get_texture_streaming() -> tristate;
auto set_texture_streaming( tristate ) -> void;

auto compute_accel_from_string( std::string_view ) -> compute_accel;
auto compute_accel_to_string( compute_accel )      -> std::string_view;

auto tristate_from_string( std::string_view ) -> tristate;
auto tristate_to_string( tristate ) -> std::string_view;

} // namespace preload_config
