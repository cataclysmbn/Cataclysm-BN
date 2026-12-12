#pragma once
#if defined(CATA_SDL)

#    include <SDL3/SDL_gpu.h>

namespace cata_gpu {

auto init() -> void;
auto shutdown() -> void;

// Returns the active GPU device, or nullptr if device creation failed or
// shutdown already ran.
auto get_device() -> SDL_GPUDevice*;

// SDL_shadercross emits Metal compute kernels as main0 while the other
// backends keep the HLSL entry point name.
auto compute_shader_entrypoint(SDL_GPUShaderFormat format) -> char const*;

/// Returns true when init() keeps a created GPU device. If the device cannot use the compute
/// shaders, init() drops it and the game uses the CPU compute fallback. init() keeps the device
/// if the user requires a GPU backend: compute acceleration `gpu` or `gpu_software`, or the
/// `software` backend override.
auto keep_device(bool shaders_usable, bool gpu_required) -> bool;

} // namespace cata_gpu

#endif // defined( CATA_SDL )
